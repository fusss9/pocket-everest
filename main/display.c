/**
 * [INPUT]: walnut/board.h 的 HiFi 引脚和 RGB565 行带或完整校准帧
 * [OUTPUT]: 给 PPA 返回后台页。回读和校准帧用标量换序。CO5300 只在有效刷新边沿提交整帧。统计实际换帧间隔与 DMA 耗时。V17 实测每页从姿态采样到推屏过半的时间，平滑后给姿态外推
 * [POS]: QSPI 请求 60 MHz。珠峰默认每个有效 TE 均可提交。天宫可选择双刷新。DMA 完成后归还
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "everest.h"
#include "board.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_heap_caps.h"
#include "esp_lcd_co5300.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <assert.h>
#define LCD_HZ 60000000
_Static_assert((SCREEN*BAND_H*2)%128==0,"各带必须独占缓存行");
#define WIRE_BYTES (SCREEN*SCREEN*2)
#define PIN_TE GPIO_NUM_35
static const char *TAG="co5300";
static esp_lcd_panel_handle_t panel;
static SemaphoreHandle_t dma_done,idle[2];
static QueueHandle_t ready;
static uint16_t *pages[2];
static int writing;
static SemaphoreHandle_t sync_pulse;
static volatile uint32_t pulse_at,period,count;
static void IRAM_ATTR on_te(void *arg){
    uint32_t t=esp_timer_get_time();
    period=t-pulse_at;pulse_at=t;count++;
    BaseType_t woke=pdFALSE;
    xSemaphoreGiveFromISR(sync_pulse,&woke);
    if(woke)portYIELD_FROM_ISR();
}
static int elapsed[2];
static int64_t stamped[2];          // 每页对应的姿态采样时刻
static volatile int lead_avg;       // 采样到推屏过半，平滑后的微秒数
static const co5300_lcd_init_cmd_t init_cmds[] = {
    {0xFE, (uint8_t[]){0x00}, 1, 0},   {0x11, (uint8_t[]){0x00}, 0, 120},
    {0xFE, (uint8_t[]){0x00}, 1, 0},   {0xC4, (uint8_t[]){0x80}, 1, 0},
    {0x3A, (uint8_t[]){0x55}, 1, 0},   {0x53, (uint8_t[]){0x20}, 1, 0},
    {0x63, (uint8_t[]){0xFF}, 1, 0},   // 绘制窗口统一由驱动按 460 × 460 和 X_GAP 设置。
    {0x35, (uint8_t[]){0x00}, 1, 0},
    {0x29, (uint8_t[]){0x00}, 0, 60},  {0x51, (uint8_t[]){0x00}, 1, 0},
    {0x58, (uint8_t[]){0x07}, 1, 10},
};
static bool color_done(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *e, void *ctx)
{
    (void)io; (void)e; (void)ctx;
    BaseType_t woke = pdFALSE;
    xSemaphoreGiveFromISR(dma_done, &woke);
    return woke == pdTRUE;
}
static void wait_dma(int y)
{
    if (xSemaphoreTake(dma_done, pdMS_TO_TICKS(1000)) != pdTRUE) {
        ESP_LOGE(TAG, "LCD DMA completion timeout at row %d", y);
        abort();
    }
}
static void pusher(void *arg){
    uint32_t last=0,prior=0;
    unsigned one=0,two=0,late=0,timeout=0,worst=0;
    int64_t lead_sum=0;
    unsigned lead_n=0;
    for(;;){
        int k;
        xQueueReceive(ready,&k,portMAX_DELAY);
        // 珠峰使用下一条有效边沿。双刷新模式至少间隔两个边沿。
        // 丢弃旧脉冲。错过窗口时保留上帧，防止在面板扫描中间启动。
        bool synced=false;
        for(int attempt=0;attempt<3 && !synced;attempt++){
            if(xSemaphoreTake(sync_pulse,pdMS_TO_TICKS(24))){
                synced=(uint32_t)esp_timer_get_time()-pulse_at<800;
#if defined(HIFI_DOUBLE_TE)
                if(last && count-last<2)synced=false;
#endif
            }else{
                timeout++;
                if(timeout==1)ESP_LOGW(TAG,"TE timeout, holding frame");
            }
        }
        if(!synced){
            xSemaphoreGive(idle[k]);
            continue;
        }
        uint32_t seq=count;
        int64_t start=esp_timer_get_time();
        ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(panel,0,0,SCREEN,SCREEN,pages[k]));
        if(last){
            uint32_t span=seq-last,us=(uint32_t)start-prior;
            if(span==1)one++;
            else if(span==2)two++;
            else late++;
            if(us>worst)worst=us;
        }
        prior=(uint32_t)start;last=seq;
        wait_dma(SCREEN);
        elapsed[k]=esp_timer_get_time()-start;
        if(stamped[k]){
            // 推屏与面板扫描同步，画面中间约在推送过半时亮起
            int lead=(int)(start+elapsed[k]/2-stamped[k]);
            if(lead>0 && lead<200000){
                lead_avg=lead_avg?lead_avg+(lead-lead_avg)/8:lead;
                lead_sum+=lead;lead_n++;
            }
        }
        if(one+two+late>=60){
            ESP_LOGI(TAG,"cadence one=%u two=%u late=%u timeout=%u max_us=%u period=%u dma_us=%d lead_us=%d",
                     one,two,late,timeout,worst,period,elapsed[k],lead_n?(int)(lead_sum/lead_n):0);
            one=two=late=timeout=worst=0;
            lead_sum=0;lead_n=0;
        }
        xSemaphoreGive(idle[k]);
    }
}

static void init_display(void)
{
#ifdef PIN_LCD_VCI_EN
    gpio_set_direction(PIN_LCD_VCI_EN, GPIO_MODE_OUTPUT);   /* 屏的供电开关，先开再初始化面板 */
    gpio_set_level(PIN_LCD_VCI_EN, 1);
    vTaskDelay(pdMS_TO_TICKS(20));
#endif
    dma_done = xSemaphoreCreateBinary();
    sync_pulse=xSemaphoreCreateBinary();
    assert(dma_done && sync_pulse);
    for(int k=0;k<2;k++){
        pages[k]=heap_caps_aligned_alloc(128,(WIRE_BYTES+127)&~127,MALLOC_CAP_SPIRAM|MALLOC_CAP_DMA);
        ESP_ERROR_CHECK(pages[k]?ESP_OK:ESP_ERR_NO_MEM);
    }
    gpio_config_t te={.pin_bit_mask=1ULL<<PIN_TE,.mode=GPIO_MODE_INPUT,
                      .pull_down_en=GPIO_PULLDOWN_ENABLE,.intr_type=GPIO_INTR_POSEDGE};
    ESP_ERROR_CHECK(gpio_config(&te));
    ESP_ERROR_CHECK(gpio_install_isr_service(0));
    ESP_ERROR_CHECK(gpio_isr_handler_add(PIN_TE,on_te,NULL));
    const spi_bus_config_t bus = CO5300_PANEL_BUS_QSPI_CONFIG(PIN_LCD_PCLK, PIN_LCD_D0, PIN_LCD_D1, PIN_LCD_D2, PIN_LCD_D3, WIRE_BYTES);
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO));
    esp_lcd_panel_io_handle_t io = NULL;
    const esp_lcd_panel_io_spi_config_t io_cfg = {
        .cs_gpio_num = PIN_LCD_CS, .dc_gpio_num = -1, .spi_mode = 0, .pclk_hz = LCD_HZ,
        .trans_queue_depth = 1, .on_color_trans_done = color_done,
        .lcd_cmd_bits = 32, .lcd_param_bits = 8, .flags = {.quad_mode = true, .psram_dma_direct = true},
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI2_HOST, &io_cfg, &io));
    co5300_vendor_config_t vendor = {
        .init_cmds = init_cmds, .init_cmds_size = sizeof init_cmds / sizeof init_cmds[0], .flags = {.use_qspi_interface = 1},
    };
    const esp_lcd_panel_dev_config_t pcfg = {
        .reset_gpio_num = PIN_LCD_RST, .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB, .bits_per_pixel = 16, .vendor_config = &vendor,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_co5300(io, &pcfg, &panel));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel));
    ESP_ERROR_CHECK(esp_lcd_panel_set_gap(panel, X_GAP, 0));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel, true));
    ESP_ERROR_CHECK(esp_lcd_panel_co5300_set_brightness(panel, 100));
}

void display_init(void){
    init_display();

    ready=xQueueCreate(2,sizeof(int));
    assert(ready);
    for(int k=0;k<2;k++){
        idle[k]=xSemaphoreCreateBinary();
        assert(idle[k]);
        xSemaphoreGive(idle[k]);
    }
    BaseType_t started=xTaskCreatePinnedToCore(pusher,"lcd",4096,NULL,5,NULL,1);
    ESP_ERROR_CHECK(started==pdPASS?ESP_OK:ESP_ERR_NO_MEM);
}
uint16_t *display_begin(void){
    xSemaphoreTake(idle[writing],portMAX_DELAY);
    return pages[writing];
}
static void display_band(const uint16_t *src,int first,int stride){
    // 每核独占不相交的行。提交前只写后台页。
    for(int r=0;r<BAND_H && first+r<SCREEN;r++){
        const uint32_t *in=(const uint32_t *)(src+r*stride);
        uint32_t *out=(uint32_t *)(pages[writing]+(first+r)*SCREEN);
        #pragma GCC unroll 8
        for(int x=0;x<SCREEN/2;x++){
            uint32_t v=__builtin_bswap32(in[x]);
            out[x]=(v<<16)|(v>>16);
        }
    }
}
static int64_t next_stamp;
// 先记下，交出页面时才写进该页：调用时这一页可能还在推屏，推屏任务还没读它的旧时刻
void display_stamp(int64_t sampled_us){next_stamp=sampled_us;}
int display_lead_us(void){return lead_avg;}
int display_present(void){
    int last=elapsed[writing];
    stamped[writing]=next_stamp;
    xQueueSend(ready,&writing,portMAX_DELAY);
    writing^=1;
    return last;
}
int display_submit(const uint16_t *frame){
    display_begin();
    for(int y=0;y<SCREEN;y+=BAND_H)display_band(frame+y*STRIDE,y,STRIDE);
    return display_present();
}
