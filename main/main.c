/**
 * [INPUT]: CST820、QMI8658、PCF85063、SNTP 和 HTTPS 天气、GPIO61 和单独的 everest NVS 命名空间
 * [OUTPUT]: 变速横扫分轴释放与双向修复诊断、个人视角、离座首停、换握与放置回正驱动、按采样到推屏中点耗时外推观察角（V17）的双向昼夜选时、长按换季、触屏滑动、三维网格和双击峰顶 HUD、分带静置提示、校准步骤与支架存档诊断、串口统计、Wi-Fi 六轴流和双向峰顶同步、静态与运动帧回读与 12 秒运动测试
 * [POS]: 独立 HiFi 入口，采样与 LCD 发送分核。正常帧在后台页组装，回读与校准使用独立帧
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "summit.h"
#include "personal.h"
#include "day.h"
#include "summit_net.h"
#include "lead.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include <string.h>
#include "board.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static const char *TAG="everest";
static i2c_master_dev_handle_t imu;
static nvs_handle_t settings;
static bool nvs_ok;
static i2c_master_dev_handle_t touch;
static Weather weather;
static int64_t last_weather;
static void setup_touch(i2c_master_bus_handle_t bus){
    gpio_config_t rst={.pin_bit_mask=1ULL<<PIN_TP_RST,.mode=GPIO_MODE_OUTPUT};
    ESP_ERROR_CHECK(gpio_config(&rst));
    gpio_set_level(PIN_TP_RST,0);vTaskDelay(pdMS_TO_TICKS(200));
    gpio_set_level(PIN_TP_RST,1);vTaskDelay(pdMS_TO_TICKS(200));
    i2c_device_config_t cfg={.dev_addr_length=I2C_ADDR_BIT_LEN_7,.device_address=0x15,.scl_speed_hz=400000};
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus,&cfg,&touch));
    uint8_t reg=0xa7,id=0;
    esp_err_t err=i2c_master_transmit_receive(touch,&reg,1,&id,1,10);
    ESP_LOGI(TAG,"touch=CST820 id=0x%02x status=%s",id,esp_err_to_name(err));
}
static Personal personal;
static Edit selection;
static bool tapped(Tap *t,int64_t now,Observer *o,Pose *p){
    uint8_t reg=0,data[7];
    if(i2c_master_transmit_receive(touch,&reg,1,data,sizeof data,4)!=ESP_OK)return false;
    bool contact=data[2]==1;
    int x=((data[3]&15)<<8)|data[4],y=((data[5]&15)<<8)|data[6];
    if(personal.page){
        selection=personal_touch(&personal,o,p,contact,x,y);
        return false;
    }
    if(contact&&!t->down&&now>=t->lockout)ESP_LOGI(TAG,"tap x=%d y=%d",x,y);
    static int dx,dy,prior_y;
    static bool seeking,held;
    if(now<t->lockout)return false;
    if(contact){
        dx=t->down?x-t->x:0;
        dy=t->down?y-t->y:0;
        if(!t->down){seeking=held=false;prior_y=y;}
        if(t->down&&!t->drag&&now-t->began>=700000&&abs(dx)<22&&abs(dy)<22){
            day_season((daylight_frame.pick+1)%5,now);
            held=t->drag=true;
        }
        if(!held&&!seeking && abs(dy)>34 && abs(dy)>abs(dx)*2){
            seeking=true;
            prior_y=t->y+(dy>0?34:-34);
        }
        if(seeking){
            day_drag(y-prior_y,now);
            prior_y=y;
            t->drag=true;
        }
    }else if(t->down && seeking){
        ESP_LOGI(TAG,"seek=%.3f",daylight_frame.hour);
        seeking=false;
    }else if(t->down && !held && abs(dx)>=72 && abs(dx)>abs(dy)*2){
        day_swipe(dx,now);
        t->drag=true;
    }
    return double_tap(t,contact,x,y,now);
}
// --- 桌面验收。只回读一次送屏前的可见像素，首尾标识用于检查丢包 ---
static bool capture,motion_shot;
static int shot_x,shot_y;
static int64_t sweep_start;
static void send_frame(const uint16_t *fb){
    const char header[]="@RGB565,460,460\n";
    const char footer[]="\n@END\n";
    usb_serial_jtag_write_bytes(header,sizeof header-1,pdMS_TO_TICKS(100));
    for(int y=0;y<SCREEN;y++){
        int count=usb_serial_jtag_write_bytes(fb+y*STRIDE,SCREEN*2,pdMS_TO_TICKS(100));
        if(count!=SCREEN*2)return;
    }
    usb_serial_jtag_write_bytes(footer,sizeof footer-1,pdMS_TO_TICKS(100));
}
static void accept_weather(Weather w,int64_t now){
    bool changed=memcmp(&weather,&w,sizeof w)!=0;
    weather=w;last_weather=now;
    if(changed && nvs_ok){
        esp_err_t err=nvs_set_blob(settings,"wx1",&weather,sizeof weather);
        if(err==ESP_OK)err=nvs_commit(settings);
        if(err!=ESP_OK)ESP_LOGW(TAG,"cache: %s",esp_err_to_name(err));
    }
    ESP_LOGI(TAG,"wx=%d %04d temp10=%d pressure10=%d wind10=%d",w.date,w.hm,w.temp,w.pressure,w.wind);
}
static bool usb_poll(int64_t now){
    static unsigned len;
    static char line[128];
    static bool discard;
    char bytes[64];
    int n=usb_serial_jtag_read_bytes(bytes,sizeof bytes,0);
    bool demo=false;
    for(int i=0;i<n;i++){
        char ch=bytes[i];
        if(ch!='\n' && ch!='\r'){
            if(len<sizeof line-1)line[len++]=ch;else discard=true;
            continue;
        }
        line[len]=0;len=0;
        if(discard){discard=false;memset(line,0,sizeof line);continue;}
        if(!strncmp(line,"@NET,",5)){
            net_configure(line+5);
            memset(line,0,sizeof line);
            continue;
        }
        int value;char extra;
        if(sscanf(line,"@SEASON,%d%c",&value,&extra)==1){day_season(value,now);continue;}
        if(sscanf(line,"@DAY,%d%c",&value,&extra)==1){day_select(value,now);continue;}
        if(sscanf(line,"@MINUTE,%d%c",&value,&extra)==1){day_preview(value,now);continue;}
        if(!strcmp(line,"@SWEEP")){sweep_start=now;continue;}
        if(!strcmp(line,"@ZOOM")){demo=true;continue;}
        if(!strncmp(line,"@FRAME,",7)||!strncmp(line,"@MOVEF,",7)){
            int x,y;char tail;
            if(sscanf(line+7,"%4d,%4d%c",&x,&y,&tail)==2 && abs(x)<=100 && abs(y)<=100){
                motion_shot=line[1]=='M';capture=true;shot_x=x;shot_y=y;
            }
            continue;
        }
        if(net_configured())continue;
        if(clock_sync(line,now)){
            ClockTime c=clock_read(now);
            ESP_LOGI(TAG,"clock=%08d %06d",c.date,c.hms);
            continue;
        }
        Weather w;
        if(!weather_parse(line,&w))continue;
        accept_weather(w,now);
    }
    return demo;
}
static bool put(uint8_t reg,uint8_t value){
    uint8_t buf[]={reg,value};
    return i2c_master_transmit(imu,buf,2,20)==ESP_OK;
}
static bool read_reg(uint8_t reg,uint8_t *data,size_t n){
    return i2c_master_transmit_receive(imu,&reg,1,data,n,20)==ESP_OK;
}
static bool setup_imu(void){
    i2c_master_bus_config_t cfg={.i2c_port=I2C_NUM_0,.sda_io_num=PIN_TP_SDA,.scl_io_num=PIN_TP_SCL,
        .clk_source=I2C_CLK_SRC_DEFAULT,.glitch_ignore_cnt=7,.flags.enable_internal_pullup=true};
    i2c_master_bus_handle_t bus;
    ESP_ERROR_CHECK(i2c_new_master_bus(&cfg,&bus));
    clock_init(bus,esp_timer_get_time());
    setup_touch(bus);
    i2c_device_config_t dev={.dev_addr_length=I2C_ADDR_BIT_LEN_7,.device_address=IMU_ADDR,.scl_speed_hz=400000};
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus,&dev,&imu));
    uint8_t id=0;
    bool ok=read_reg(0,&id,1)&&id==5&&put(8,0)&&put(2,0x40)&&put(3,0x15)
        &&put(4,0x65)&&put(8,3);  // ±4 g 和 ±1024 °/s，同频采样
    ESP_LOGI(TAG,"imu: QMI8658 WHO_AM_I=0x%02x six_axis=%s",id,ok?"ready":"error");
    return ok;
}
// 连读同一时刻的加速度与角速度。向桌面同步同帧姿态。
static Vec sample(int16_t a[6],Vec *gyro){
    uint8_t d[12];
    if(!read_reg(0x35,d,sizeof d))return (Vec){0};
    for(int i=0;i<6;i++)a[i]=(int16_t)(d[2*i]|d[2*i+1]<<8);
    *gyro=(Vec){a[3]/32.f,a[4]/32.f,a[5]/32.f};
    return (Vec){a[0]/8192.f,a[1]/8192.f,a[2]/8192.f};
}
static void load(Motion *m){
    m->active=(Cal){.version=1,.ry=1,.dx=1};
    nvs_ok=nvs_flash_init()==ESP_OK && nvs_open("everest",NVS_READWRITE,&settings)==ESP_OK;
    Cal c;
    size_t n=sizeof c;
    bool found=nvs_ok && nvs_get_blob(settings,"cal1",&c,&n)==ESP_OK && n==sizeof c && cal_valid(&c);
    if(found)m->active=c;
    ESP_LOGI(TAG,"cal=%s nvs=%s",found?"stored":"default",nvs_ok?"ok":"unavailable");
}
static bool store(const Cal *c){
    return nvs_ok && cal_valid(c) && nvs_set_blob(settings,"cal1",c,sizeof *c)==ESP_OK && nvs_commit(settings)==ESP_OK;
}
void app_main(void){
    Motion m={0},latch={0};
    Pose pose={0};
    Observer observer={0};
    load(&m);
    ViewProfile prefs;
    size_t len=sizeof prefs;
    if(nvs_ok && nvs_get_blob(settings,"view16",&prefs,&len)==ESP_OK &&
       len==sizeof prefs && profile_valid(&prefs))observer.profile=prefs;
    ESP_LOGI(TAG,"profile left=%.1f right=%.1f dock=%.3f,%.3f,%.3f",observer.profile.left,
             observer.profile.right,observer.profile.dock.x,observer.profile.dock.y,observer.profile.dock.z);
    size_t bytes=sizeof weather;
    if(!nvs_ok || nvs_get_blob(settings,"wx1",&weather,&bytes)!=ESP_OK || bytes!=sizeof weather)weather=(Weather){0};
    usb_serial_jtag_driver_config_t cfg=USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    cfg.rx_buffer_size=256;cfg.tx_buffer_size=4096;
    bool usb=usb_serial_jtag_is_driver_installed() || usb_serial_jtag_driver_install(&cfg)==ESP_OK;
    if(usb)usb_serial_jtag_vfs_use_driver();
    Zoom zoom={0};Tap tap={0};
    gpio_config_t key={.pin_bit_mask=1ULL<<PIN_KEY,.mode=GPIO_MODE_INPUT,.pull_up_en=GPIO_PULLUP_ENABLE};
    ESP_ERROR_CHECK(gpio_config(&key));
    display_init();
    bool online=setup_imu();
    views_init();
    uint16_t *fb=frame_alloc();
    // 网络和 TLS 仅在绘图任务等待另一核或主动让出时间时运行。
    vTaskPrioritySet(NULL,2);
    // 先提交完整首帧，再启动后台联网。
    views_draw(NULL,0,0,0,&(Hud){0},false,NOTE_STILL);
    net_start();

    ESP_LOGI(TAG,"CO5300 460x460 60MHz PSRAM_free=%u key=GPIO61",(unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    int64_t last=esp_timer_get_time(),log_at=last,prev=last,pressed=0,banner=0;
    int frames=0,draw=0,send=0,worst=0;
    bool error=false,saved=false,demo_finished=true;
    int failures=0;
    unsigned center=0;
    uint16_t revision=0;
    Lead lead={0};
    unsigned lead_center=0;
    // 仅串口 @SWEEP 启用扫角。上电即使用真实姿态。
    const int64_t boot=last;

    for(;;){
        int64_t now=esp_timer_get_time();
        float dt=(now-last)*1e-6f;
        last=now;
        Vec gyro={0};
        int16_t raw[6]={0};
        Vec accel=online?sample(raw,&gyro):(Vec){0};
        motion_update(&m,accel,fminf(.06f,dt));
        bool was_ready=pose.ready;
        GripPhase phase=observer.phase;
        unsigned returns=observer.correction.returns;
        bool repaired=observer.recovery.confirmed;
        observe_update(&observer,&pose,&m.active,accel,gyro,dt);
        if(personal.page){
            Page step=personal.page;
            FitHint hint=personal.hint;
            personal_update(&personal,&observer,&pose,dt);
            if(step!=personal.page || hint!=personal.hint)
                ESP_LOGI(TAG,"fit step=%d next=%d hint=%d",step,personal.page,personal.hint);
        }
        const ViewCenter *fix=&observer.correction;
        if(phase==CARRY && observer.phase==WATCH)
            ESP_LOGI(TAG,"pickup end=%s age=%.3f arc=%.2f split=%d",
                     observer.recovery.enabled?(observer.turn_time>=.05f?"turn":"timeout"):"settle",
                     observer.age,observer.turn_arc,observer.pitch_follow>0);
        if(!repaired && observer.recovery.confirmed)
            ESP_LOGI(TAG,"repair yaw=%.2f pitch=%.2f",observer.recovery.aim.yaw,observer.recovery.aim.pitch);
        if(fix->returns>returns)
            ESP_LOGI(TAG,"return=%u yaw,pitch=%.2f,%.2f center=%.2f,%.2f lock=%d",
                     fix->returns,fix->last.yaw,fix->last.pitch,fix->center.yaw,fix->center.pitch,fix->locked);
        if(phase!=observer.phase)
            ESP_LOGI(TAG,"grip=%d lifts=%u pitch=%.1f yaw=%.1f",observer.phase,observer.lifts,
                     observer.angles.x,observer.angles.y);
        if(!was_ready && pose.ready)ESP_LOGI(TAG,"V18.2 ready axis=%d bias=%.2f,%.2f,%.2f",
            pose.axis,pose.bias.x,pose.bias.y,pose.bias.z);
        failures=m.valid?0:failures+1;
        if(!online || failures>30)m.stage=UNAVAILABLE;
        else if(m.valid && m.stage==UNAVAILABLE)m.stage=SCENE;
        if(m.stage==UNAVAILABLE && personal.page)personal_close(&personal,&observer,&pose,false);
        bool down=gpio_get_level(PIN_KEY)==0;
        if(down && !pressed){pressed=now;latch=m;demo_finished=true;}
        if(!down && pressed){
            int64_t elapsed=now-pressed;
            pressed=0;
            if(elapsed>35000 && online && m.stage!=UNAVAILABLE){
                bool held=elapsed>=850000;
                if(personal.page || (held && m.stage==SCENE)){
                    if(!personal.page)personal_open(&personal,&observer);
                    else if(held)personal_close(&personal,&observer,&pose,false);
                    tap=(Tap){.lockout=now+250000};
                    banner=0;
                }else{
                    bool recenter=!held && m.stage==SCENE;
                    if(!held && latch.ready && m.valid)m=latch;
                    Cal prior=m.active;
                    bool commit=!recenter && motion_key(&m,held);
                    if(recenter){observe_center(&observer,&pose);center++;}
                    error=saved=false;
                    if(commit){
                        saved=store(&m.active);
                        if(!saved){error=true;m.active=prior;}
                        else {observe_center(&observer,&pose);center++;}
                    }
                    banner=(!held && m.stage==SCENE)?now+950000:0;
                }
                ESP_LOGI(TAG,"key=%s stage=%d ready=%d save=%d err=%d",held?"long":"short",m.stage,m.ready,saved,error);
            }
        }
        Weather fresh;
        if(net_sample(&fresh,now))accept_weather(fresh,now);
        bool command=usb && usb_serial_jtag_is_connected() && usb_poll(now);
        net_day(now);
        if(net_center(center) && pose.ready && m.stage==SCENE && !personal.page){
            observe_center(&observer,&pose);
            center++;
            ESP_LOGI(TAG,"web center=%u",center);
        }
        selection=STAY;
        bool twice=m.stage==SCENE && tapped(&tap,now,&observer,&pose);
        if(selection==AXES){
            personal_close(&personal,&observer,&pose,false);
            motion_key(&m,true);
        }else if(selection==STORE_VIEW){
            const ViewProfile *v=&personal.draft;
            saved=nvs_ok && profile_valid(v) &&
                nvs_set_blob(settings,"view16",v,sizeof *v)==ESP_OK && nvs_commit(settings)==ESP_OK;
            error=!saved;
            ESP_LOGI(TAG,"profile saved=%d left=%.1f right=%.1f dock=%.3f,%.3f,%.3f",
                     saved,v->left,v->right,v->dock.x,v->dock.y,v->dock.z);
            personal_close(&personal,&observer,&pose,saved);
            tap=(Tap){.lockout=now+300000};
            banner=now+950000;
        }
        bool remote=net_zoom(revision,zoom.close);
        if((twice||command||remote) && m.stage==SCENE && !personal.page){
            demo_finished=true;banner=0;
            zoom.close=!zoom.close;
            revision++;
            zoom.started=zoom.last=now;zoom.frames=0;zoom.worst_us=0;
            ESP_LOGI(TAG,"zoom=%s source=%s",zoom.close?"in":"out",twice?"touch":command?"USB":"Wi-Fi");
        }
        float z=zoom_tick(&zoom,dt);
        bool fresh_wx=last_weather && now-last_weather<(net_configured()?125000000:65000000);
        int64_t t=esp_timer_get_time();
        float x=pose.x,y=pose.y;
        if(personal.page || down || twice || command || remote || m.stage!=SCENE || now-sweep_start>=12000000)sweep_start=0;
        int64_t age=now-(sweep_start?sweep_start:boot);
        int length=sweep_start?12000000:4000000;
        bool demo=(sweep_start || !demo_finished) && age<length && m.stage==SCENE;
        if(!demo)demo_finished=true;
        if(demo){
            float phase=age*1.57079633e-6f;
            float fade=fminf(1,(length-age)/350000.f);
            x=fade*sinf(phase)+(1-fade)*pose.x;
            y=fade*(.72f*sinf(phase)+.28f*sinf(2*phase))+(1-fade)*pose.y;
        }
        // V17：画面比姿态晚约 40 至 50 ms 上屏。正常观看时按实测延迟把观察角往前推，回正时丢掉历史
        bool watching=pose.ready && lead_watching(&observer) && m.stage==SCENE && !personal.page && !demo && !capture;
        lead_track(&lead,pose.x,pose.y,dt,watching,!watching || center!=lead_center);
        lead_center=center;
        if(watching)lead_apply(&lead,lead_seconds(display_lead_us()),&x,&y);
        display_stamp(now);
        bool full=personal.page || capture || m.stage!=SCENE;
        LevelNote note=NOTE_NONE;
        if(!personal.page && !capture){
            if(!pose.ready && !demo)note=NOTE_STILL;
            else if(now<banner)note=error?NOTE_ERROR:saved?NOTE_SAVED:NOTE_OK;
        }
        if(m.stage==SCENE){
            if(capture){x=shot_x*.01f;y=shot_y*.01f;}
            Hud h={0};
            if(!personal.page && z>.5f){
                h=(Hud){weather,clock_read(now),lroundf(fminf(1,(z-.5f)*4)*32),altitude_cm(&zoom),fresh_wx};
            }
            send+=views_draw(full?fb:NULL,x,y,z,&h,capture && motion_shot,note);
            if(personal.page)personal_draw(fb,&personal);
        }else level_draw(fb,&m,false,false);
        if(full && !(capture && motion_shot && m.stage==SCENE))send+=display_submit(fb);
        net_observer(&observer,pose.ready);
        if(online && m.valid)net_imu(now,raw,center,&m.active,&zoom,revision,&weather,fresh_wx);
        draw+=esp_timer_get_time()-t;
        if(capture){
            capture=false;
            if(m.stage==SCENE){
                send_frame(fb);
                // 回读独占 USB。暂停积分，避免将传输间隔识别为重新上电。
                last=esp_timer_get_time();
            }
        }

        if(zoom.started){
            int64_t end=esp_timer_get_time();
            int gap=end-zoom.last;
            if(gap>zoom.worst_us)zoom.worst_us=gap;
            zoom.last=end;zoom.frames++;
            if(zoom.progress==(zoom.close?1.f:0.f)){
                ESP_LOGI(TAG,"zoom=done close=%d frames=%u duration=%.1f ms max=%.1f ms",
                    zoom.close,zoom.frames,(end-zoom.started)/1000.f,zoom.worst_us/1000.f);
                zoom.started=0;
            }
        }
        int interval=(int)(now-prev);prev=now;
        if(interval>worst)worst=interval;
        frames++;
        if(now-log_at>=1000000){
            ESP_LOGI(TAG,"%s fps=%.1f draw=%.2f push=%.2f max=%.1f ms lead=%.1f ms gain=%.2f imu=%d raw=%.3f,%.3f,%.3f view=%.2f,%.2f stage=%d fusion=%d gyro=%.1f,%.1f,%.1f",
                demo?"sweep":"live",frames*1e6f/(now-log_at),draw/1000.f/frames,send/1000.f/frames,worst/1000.f,lead_seconds(display_lead_us())*1e3f,lead.gain,
                m.valid,m.smooth.x,m.smooth.y,m.smooth.z,x,y,m.stage,pose.ready,gyro.x,gyro.y,gyro.z);
            ClockTime c=clock_read(now);
            ESP_LOGI(TAG,"hud=%d usb=%d weather=%d clock=%06d altitude_cm=%d net=%d",
                     zoom.close,usb,weather.date,c.hms,altitude_cm(&zoom),net_configured());
            ESP_LOGI(TAG,"solar=%.3f axes=%.3f,%.3f,%.3f,%.3f",daylight_frame.hour,m.active.rx,m.active.ry,m.active.dx,m.active.dy);
            log_at=now;frames=draw=send=worst=0;
            // 高负荷时两核都能连续取得行带。每秒给空闲任务一次确定的执行窗口。
            vTaskDelay(2);
        }
        // 显示任务在下一次提交前阻塞，主循环无需叠加软件定时。
    }
}
