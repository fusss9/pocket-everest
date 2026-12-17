/**
 * [INPUT]: 固件内嵌的三维网格、460 像素云雾蒙版、日照与双层云场、主峰色表、近脊 JPEG 和留雪图
 * [OUTPUT]: 锁定双核风场时刻、构造漫反射、双核分带绘制、原生内壁与地形合成后由 PPA 换序写入后台页、合成 HUD 与静置回正提示并完整交接一帧。回读时输出整帧
 * [POS]: 双核按负载领取行带。全部姿态使用同一采样。双槽依次转交 PPA，复用前等待读取结束。山体、云、HUD 和玻璃 叠加到原生像素
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "day.h"
#include "summit.h"
#include <string.h>
#include <stdatomic.h>
#include "driver/jpeg_decode.h"
#include "driver/ppa.h"
#include <assert.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
extern unsigned profile[2][6];
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

extern const uint8_t mesh_start[] asm("_binary_day_mesh_bin_start");
extern const uint8_t mesh_end[] asm("_binary_day_mesh_bin_end");
extern const uint8_t fog[] asm("_binary_day_fog_bin_start");
extern const uint8_t fog_end[] asm("_binary_day_fog_bin_end");
extern const uint8_t ledge[] asm("_binary_day_ledge_jpg_start");
extern const uint8_t ledge_end[] asm("_binary_day_ledge_jpg_end");
static Model model;
static Camera camera __attribute__((aligned(128)));
static SemaphoreHandle_t begin,done;
enum { BAND=BAND_H, BYTES=(BAND*ROW*2+127)&~127 };
_Static_assert((BAND*ROW*2)%128==0,"分带起点须对齐");
static atomic_int pending;
static uint16_t *wire,*target;
static ppa_client_handle_t scaler[2];

static const Hud *overlay;
static LevelNote frame_note;
static uint16_t *scratch[2][2];
static SemaphoreHandle_t copied[2];

static uint16_t *pixels(size_t size){
    uint16_t *p=heap_caps_aligned_alloc(128,size,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    ESP_ERROR_CHECK(p?ESP_OK:ESP_ERR_NO_MEM);
    return p;
}
uint16_t *frame_alloc(void){return pixels(FRAME_SIZE);}
static uint16_t *decode(jpeg_decoder_handle_t jpeg,const Surface *s,const uint8_t *src,size_t n){
    const jpeg_decode_cfg_t cfg={.output_format=JPEG_DECODE_OUT_FORMAT_RGB565,
        .rgb_order=JPEG_DEC_RGB_ELEMENT_ORDER_BGR,.conv_std=JPEG_YUV_RGB_CONV_STD_BT601};
    jpeg_decode_memory_alloc_cfg_t mem={.buffer_direction=JPEG_DEC_ALLOC_INPUT_BUFFER};
    uint32_t bytes=s->width*s->height*2,out=0;
    uint16_t *dst=pixels(bytes);
    size_t allocated;
    uint8_t *input=jpeg_alloc_decoder_mem(n+128,&mem,&allocated);
    ESP_ERROR_CHECK(input?ESP_OK:ESP_ERR_NO_MEM);
    memcpy(input,src,n);
    ESP_ERROR_CHECK(jpeg_decoder_process(jpeg,&cfg,input,n,(uint8_t *)dst,bytes,&out));
    ESP_ERROR_CHECK(out==bytes?ESP_OK:ESP_ERR_INVALID_SIZE);
    heap_caps_free(input);
    return dst;
}
// 山体和近脊集中在下方。从下到上分派，避免在每对行带之间等待。
static bool band_done(ppa_client_handle_t client,ppa_event_data_t *event,void *sem){
    BaseType_t woke=pdFALSE;
    xSemaphoreGiveFromISR(sem,&woke);
    return woke==pdTRUE;
}
// PPA 只读片内合成结果。两核写入互斥的后台页区域。
static void transfer(int core,const uint16_t *src,int row){
    const ppa_srm_oper_config_t cfg={
        .in={.buffer=src,.pic_w=ROW,.pic_h=BAND,.block_w=ROW,.block_h=(row+BAND<=VIEW?BAND:VIEW-row),.srm_cm=PPA_SRM_COLOR_MODE_RGB565},
        .out={.buffer=wire,.buffer_size=(VIEW*VIEW*2+127)&~127,.pic_w=VIEW,.pic_h=VIEW,
              .block_offset_y=row,.srm_cm=PPA_SRM_COLOR_MODE_RGB565},
        .scale_x=1,.scale_y=1,.byte_swap=true,.mode=PPA_TRANS_MODE_NON_BLOCKING,.user_data=copied[core]};
    ESP_ERROR_CHECK(ppa_do_scale_rotate_mirror(scaler[core],&cfg));
}
static void wait_copy(int core){
    if(xSemaphoreTake(copied[core],pdMS_TO_TICKS(500))!=pdTRUE)abort();
}
static void raster(int core){
    assert(xPortGetCoreID()==core);
    int slot=0;
    bool sending=false;
    for(;;){
        int i=atomic_fetch_sub_explicit(&pending,1,memory_order_relaxed)-1;
        if(i<0)break;
        int row=i*BAND;
        int end=row+BAND<=VIEW?row+BAND:VIEW;
        uint16_t *p=scratch[core][slot];
        unsigned start=esp_timer_get_time();
        mesh_room(&camera,p,row,end);
        profile[core][0]+=esp_timer_get_time()-start;
        mesh_surface(&model,&camera,p,row,end);
        start=esp_timer_get_time();
        hud_band(p,row,end,ROW,overlay);
        profile[core][4]+=esp_timer_get_time()-start;
        unsigned tick=esp_timer_get_time();
        mesh_rim(&camera,p,row,end);
        if(frame_note)level_note_band(p,row,end,ROW,frame_note);
        profile[core][3]+=esp_timer_get_time()-tick;
        tick=esp_timer_get_time();
        if(target){
            for(int j=0;j<end-row;j++)memcpy(target+(row+j)*STRIDE,p+j*ROW,ROW*2);
        }else{
            if(sending)wait_copy(core);
            transfer(core,p,row);
            sending=true;
            slot^=1;
        }
        profile[core][5]+=esp_timer_get_time()-tick;
    }
    if(sending)wait_copy(core);
}
static void raster_task(void *unused){
    for(;;){
        xSemaphoreTake(begin,portMAX_DELAY);
        raster(1);
        xSemaphoreGive(done);
    }
}
void views_init(void){
    const uint16_t *rgb[SURFACES]={0};
    size_t size=mesh_end-mesh_start;
    void *geometry=heap_caps_malloc(size,MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT);
    ESP_ERROR_CHECK(geometry?ESP_OK:ESP_ERR_NO_MEM);
    memcpy(geometry,mesh_start,size);
    ESP_ERROR_CHECK(mesh_load(&model,geometry,size,rgb)?ESP_OK:ESP_ERR_INVALID_SIZE);
    jpeg_decoder_handle_t jpeg;
    jpeg_decode_engine_cfg_t cfg={.timeout_ms=300};
    ESP_ERROR_CHECK(jpeg_new_decoder_engine(&cfg,&jpeg));
    Surface *s=model.layer;
    ESP_ERROR_CHECK(fog_end-fog==460*460?ESP_OK:ESP_ERR_INVALID_SIZE);
    uint16_t *ridge=decode(jpeg,s+LEDGE,ledge,ledge_end-ledge);
    s[LEDGE].rgb=ridge;
    uint8_t *opacity=heap_caps_malloc(460*460,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    ESP_ERROR_CHECK(opacity?ESP_OK:ESP_ERR_NO_MEM);
    memcpy(opacity,fog,460*460);
    ESP_ERROR_CHECK(jpeg_del_decoder_engine(jpeg));
    uint16_t *index=pixels(928*928*2);
    summit_init(ridge,opacity);
    day_init(index,opacity);
    s[LAND].rgb=index;
    s[LAND].width=s[LAND].height=928;
    mesh_fog(&model,opacity);
    for(int i=0;i<2;i++){
        ESP_ERROR_CHECK(ppa_register_client(&(ppa_client_config_t){.oper_type=PPA_OPERATION_SRM,.max_pending_trans_num=1},&scaler[i]));
        copied[i]=xSemaphoreCreateBinary();
        ESP_ERROR_CHECK(copied[i]?ESP_OK:ESP_ERR_NO_MEM);
        ESP_ERROR_CHECK(ppa_client_register_event_callbacks(scaler[i],&(ppa_event_callbacks_t){.on_trans_done=band_done}));
        ESP_LOGI("views","internal largest=%u",(unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA));
        for(int j=0;j<2;j++){
            scratch[i][j]=heap_caps_aligned_alloc(128,BYTES,MALLOC_CAP_INTERNAL|MALLOC_CAP_DMA);
            if(!scratch[i][j])scratch[i][j]=pixels(BYTES);
        }
    }
    begin=xSemaphoreCreateBinary();done=xSemaphoreCreateBinary();
    ESP_ERROR_CHECK(begin&&done?ESP_OK:ESP_ERR_NO_MEM);
    ESP_ERROR_CHECK(xTaskCreatePinnedToCore(raster_task,"mesh",6144,NULL,3,NULL,1)==pdPASS?ESP_OK:ESP_ERR_NO_MEM);
    ESP_LOGI("views","V14 mesh ready triangles=%d internal_free=%u",s[LAND].n+s[LEDGE].n,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}
static void render_jobs(void){
    atomic_store_explicit(&pending,BANDS,memory_order_relaxed);
    xSemaphoreGive(begin);
    raster(0);
    xSemaphoreTake(done,portMAX_DELAY);
}
int views_draw(uint16_t *dst,float x,float y,float zoom,const Hud *hud,bool motion_shot,LevelNote note){
    int64_t now=esp_timer_get_time();
    unsigned t=now;
    mesh_day(now);
    mesh_project(&model,&camera,x,y,zoom);
    unsigned projected=esp_timer_get_time();
    overlay=hud;
    frame_note=note;
    target=motion_shot?NULL:dst;
    if(!target)wire=display_begin();
    unsigned ready=esp_timer_get_time();
    render_jobs();
    static unsigned n;
    if(++n%30==0){
        ESP_LOGI("timing","room=%d project=%u wait=%u work=%u",VIEW,projected-t,ready-projected,(unsigned)esp_timer_get_time()-ready);
        for(int i=0;i<2;i++){
            unsigned *a=profile[i];
            ESP_LOGI("timing","core=%d room=%u land=%u ridge=%u rim=%u hud=%u out=%u",i,a[0]/30,a[1]/30,a[2]/30,a[3]/30,a[4]/30,a[5]/30);
        }
        memset(profile,0,sizeof profile);
    }
    if(motion_shot){
        // 从即将送屏的页面还原像素，覆盖 PPA 字节交换和异步交接。
        for(int r=0;r<VIEW;r++)for(int x=0;x<VIEW;x++)
            dst[r*STRIDE+x]=__builtin_bswap16(wire[r*ROW+x]);
    }
    return target?0:display_present();
}
