/**
 * [INPUT]: 设备 NVS、Wi-Fi、SNTP 和 Open-Meteo HTTPS
 * [OUTPUT]: 珠峰启动时异步关联网络、非阻塞授时和气象样本
 * [POS]: 联网任务按空闲优先级发起请求与重试，主循环独占 RTC 和渲染
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "summit_net.h"
#include "esp_wifi.h"
#include "esp_netif_sntp.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "cJSON.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>

static const char *TAG="summit_net";
static const char URL[]="https://api.open-meteo.com/v1/forecast?latitude=27.9881&longitude=86.9250"
    "&elevation=8848.86&current=temperature_2m,surface_pressure,wind_speed_10m"
    "&wind_speed_unit=ms&timezone=Asia%2FShanghai&timeformat=unixtime";
typedef struct {char ssid[33],pass[64];} Network;
static QueueHandle_t networks,samples;
static EventGroupHandle_t events;
enum { ONLINE=1, TIME_READY=2, CHANGED=4, LINK=8 };
static bool configured;

// --- 仅从本机串口写入。凭据不进入固件、控制台或网页 ---
static bool credentials(Network *n,bool save){
    nvs_handle_t handle;
    if(nvs_open("everest",save?NVS_READWRITE:NVS_READONLY,&handle)!=ESP_OK)return false;
    size_t len=sizeof *n;
    esp_err_t ret=save?nvs_set_blob(handle,"station",n,len):nvs_get_blob(handle,"station",n,&len);
    if(save && ret==ESP_OK)ret=nvs_commit(handle);
    nvs_close(handle);
    return ret==ESP_OK && len==sizeof *n && n->ssid[0] && !n->ssid[32] && !n->pass[63];
}
bool net_configured(void){return configured;}
void net_configure(const char *line){
    Network n={0};
    const char *tab=strchr(line,'\t');
    if(!networks || !tab || tab==line || tab-line>32 || strlen(tab+1)<8 || strlen(tab+1)>63)return;
    memcpy(n.ssid,line,tab-line);
    strcpy(n.pass,tab+1);
    if(credentials(&n,true)){
        configured=true;
        xQueueOverwrite(networks,&n);
        xEventGroupSetBits(events,CHANGED);
        ESP_LOGI(TAG,"station stored");
    }else ESP_LOGE(TAG,"station storage failed");
    memset(&n,0,sizeof n);
}

static void on_event(void *ctx,esp_event_base_t base,int32_t id,void *data){
    if(base==IP_EVENT){
        xEventGroupSetBits(events,ONLINE);
        ESP_LOGI(TAG,"IP ready");
    }else if(id==WIFI_EVENT_STA_CONNECTED){
        xEventGroupSetBits(events,LINK);
    }else{
        xEventGroupClearBits(events,ONLINE|LINK);
        ESP_LOGW(TAG,"disconnect reason=%u",((wifi_event_sta_disconnected_t *)data)->reason);
    }
}
static void synced(struct timeval *tv){
    xEventGroupSetBits(events,TIME_READY);
}
static esp_err_t start_radio(void){
    esp_log_level_set("wifi",ESP_LOG_WARN);
    esp_err_t ret=esp_netif_init();
    if(ret!=ESP_OK)return ret;
    if((ret=esp_event_loop_create_default())!=ESP_OK)return ret;
    if(!esp_netif_create_default_wifi_sta())return ESP_ERR_NO_MEM;
    wifi_init_config_t c=WIFI_INIT_CONFIG_DEFAULT();
    c.nvs_enable=0;
    if((ret=esp_wifi_init(&c))!=ESP_OK)return ret;
    if((ret=esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_STA_DISCONNECTED,on_event,NULL))!=ESP_OK)return ret;
    if((ret=esp_event_handler_register(WIFI_EVENT,WIFI_EVENT_STA_CONNECTED,on_event,NULL))!=ESP_OK)return ret;
    if((ret=esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,on_event,NULL))!=ESP_OK)return ret;
    if((ret=esp_wifi_set_storage(WIFI_STORAGE_RAM))!=ESP_OK)return ret;
    if((ret=esp_wifi_set_mode(WIFI_MODE_STA))!=ESP_OK)return ret;
    return esp_wifi_start();
}

// --- HTTPS 只接收完整的、最近半小时内的峰顶模型数据 ---
static double field(cJSON *obj,const char *name){
    return cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(obj,name));
}
static bool unit(cJSON *obj,const char *name,const char *expected){
    const char *s=cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(obj,name));
    return s && !strcmp(s,expected);
}
static bool parse(const char *text,Weather *w){
    cJSON *root=cJSON_Parse(text);
    if(!root)return false;
    cJSON *data=cJSON_GetObjectItemCaseSensitive(root,"current");
    cJSON *units=cJSON_GetObjectItemCaseSensitive(root,"current_units");
    double stamp=field(data,"time"),age=time(NULL)-stamp;
    double temp=field(data,"temperature_2m"),press=field(data,"surface_pressure"),wind=field(data,"wind_speed_10m");
    bool valid=fabs(field(root,"elevation")-8848.86)<.5 && field(root,"utc_offset_seconds")==28800 &&
        age>=-60 && age<1800 && temp>=-100 && temp<=30 && press>=180 && press<=550 && wind>=0 && wind<=200 &&
        unit(units,"temperature_2m","°C") && unit(units,"surface_pressure","hPa") && unit(units,"wind_speed_10m","m/s");
    if(valid){
        time_t local=(time_t)stamp+28800;
        struct tm t;
        gmtime_r(&local,&t);
        *w=(Weather){(t.tm_year+1900)*10000+(t.tm_mon+1)*100+t.tm_mday,t.tm_hour*100+t.tm_min,
                     lround(temp*10),lround(press*10),lround(wind*10)};
    }
    cJSON_Delete(root);
    return valid;
}
static bool fetch(Weather *w){
    esp_http_client_config_t cfg={.url=URL,.crt_bundle_attach=esp_crt_bundle_attach,
        .timeout_ms=8000,.buffer_size=1536,.user_agent="Everest-Hifi/8"};
    esp_http_client_handle_t h=esp_http_client_init(&cfg);
    if(!h)return false;
    bool ok=false;
    esp_err_t ret=esp_http_client_open(h,0);
    int code=0;
    if(ret==ESP_OK){
        esp_http_client_fetch_headers(h);
        code=esp_http_client_get_status_code(h);
        if(code==200){
            char buf[1800];
            int n=esp_http_client_read_response(h,buf,sizeof buf-1);
            if(n>0 && esp_http_client_is_complete_data_received(h)){
                buf[n]=0;
                ok=parse(buf,w);
            }
        }
    }
    if(!ok)ESP_LOGW(TAG,"weather unavailable HTTP=%d status=%s",code,esp_err_to_name(ret));
    esp_http_client_cleanup(h);
    return ok;
}
static void weather_task(void *arg){
    Network n;
    xEventGroupWaitBits(events,CHANGED,pdFALSE,pdTRUE,portMAX_DELAY);
    esp_err_t result=start_radio();
    if(result!=ESP_OK){
        ESP_LOGE(TAG,"radio failed %s",esp_err_to_name(result));
        vTaskDelete(NULL);return;
    }
    net_imu_start();
    // TLS 握手与空闲任务分享核 0，避免连续占用两次绘图之间的所有时间。
    vTaskPrioritySet(NULL,tskIDLE_PRIORITY);
    bool started=false;
    int64_t next=0,retry=0;
    for(;;){
        int64_t now=esp_timer_get_time();
        if(xQueueReceive(networks,&n,0)==pdTRUE){
            xEventGroupClearBits(events,CHANGED|ONLINE);
            esp_wifi_disconnect();
            wifi_config_t cfg={0};
            memcpy(cfg.sta.ssid,n.ssid,32);
            memcpy(cfg.sta.password,n.pass,sizeof n.pass);
            memset(&n,0,sizeof n);
            cfg.sta.threshold.authmode=WIFI_AUTH_WPA2_PSK;
            cfg.sta.pmf_cfg.capable=true;
            result=esp_wifi_set_config(WIFI_IF_STA,&cfg);
            memset(&cfg,0,sizeof cfg);
            if(result!=ESP_OK)ESP_LOGW(TAG,"configuration failed %s",esp_err_to_name(result));
            next=retry=0;
        }
        if(!(xEventGroupGetBits(events)&ONLINE)){
            if(now>=retry){esp_wifi_connect();retry=now+12000000;}
        }else{
            if(!started){
                esp_sntp_config_t c=ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(2,ESP_SNTP_SERVER_LIST("ntp.aliyun.com","time.apple.com"));
                c.sync_cb=synced;
                started=esp_netif_sntp_init(&c)==ESP_OK;
            }
            if(now>=next && time(NULL)>=1767225600){
                Weather w;
                bool ok=fetch(&w);
                if(ok)xQueueOverwrite(samples,&w);
                ESP_LOGI(TAG,"HTTPS weather=%s internal=%u",ok?"ok":"retry",
                         (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
                next=esp_timer_get_time()+(ok?60000000:30000000);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(400));
    }
}
void net_start(void){
    networks=xQueueCreate(1,sizeof(Network));
    samples=xQueueCreate(1,sizeof(Weather));
    events=xEventGroupCreate();
    if(!samples || !events || !networks ||
       xTaskCreatePinnedToCore(weather_task,"weather",10240,NULL,1,NULL,0)!=pdPASS){
        ESP_LOGE(TAG,"network task unavailable");networks=NULL;return;
    }
    Network n={0};
    if(credentials(&n,false)){
        configured=true;
        xQueueOverwrite(networks,&n);
        xEventGroupSetBits(events,CHANGED);
#ifndef EVEREST_DAY
        // 保留其他场景原有的关联时序。珠峰在网络任务连接期间继续采样和绘图。
        xEventGroupWaitBits(events,LINK,pdFALSE,pdTRUE,pdMS_TO_TICKS(1900));
#endif
    }
}
bool net_sample(Weather *w,int64_t now){
    if(!configured)return false;
    if(xEventGroupClearBits(events,TIME_READY)&TIME_READY){
        struct timeval tv;
        gettimeofday(&tv,NULL);
        char line[32];
        snprintf(line,sizeof line,"@TIME,%lld",(long long)tv.tv_sec*1000+tv.tv_usec/1000);
        if(clock_sync(line,now))ESP_LOGI(TAG,"SNTP synced");
    }
    return xQueueReceive(samples,w,0)==pdTRUE;
}
