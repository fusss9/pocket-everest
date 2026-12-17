/**
 * [INPUT]: PCF85063 日历、SNTP 或串口的 Unix 毫秒和单调时钟
 * [OUTPUT]: 北京时间，未校时返回零日期
 * [POS]: 启动读 RTC。联网与否均由板端推进秒数
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "clock.h"
#include <time.h>
#include <stdlib.h>
#include <string.h>
static int64_t offset_ms;
static const int64_t zone_ms=8*3600000LL;

ClockTime clock_read(int64_t now){
    if(!offset_ms)return (ClockTime){0};
    int64_t ms=offset_ms+now/1000;
    time_t seconds=ms/1000;
    struct tm t;
    if(!gmtime_r(&seconds,&t))return (ClockTime){0};
    return (ClockTime){(t.tm_year+1900)*10000+(t.tm_mon+1)*100+t.tm_mday,
                        t.tm_hour*10000+t.tm_min*100+t.tm_sec,(int)(ms%1000)};
}

#ifdef ESP_PLATFORM
#include "esp_log.h"
#include <sys/time.h>
static i2c_master_dev_handle_t rtc;
static int from_bcd(int n){return (n&15)>9?-1:(n>>4)*10+(n&15);}
static uint8_t bcd(int n){return ((n/10)<<4)|(n%10);}
// 日期寄存器连续读取。停振、停计或 12 小时模式不作为有效时间。
static time_t read_rtc(void){
    uint8_t reg=0,d[11];
    if(i2c_master_transmit_receive(rtc,&reg,1,d,sizeof d,8)!=ESP_OK ||
       (d[0]&0x22) || (d[4]&0x80))return 0;
    struct tm t={.tm_year=100+from_bcd(d[10]),.tm_mon=from_bcd(d[9])-1,.tm_mday=from_bcd(d[7]),
                 .tm_hour=from_bcd(d[6]),.tm_min=from_bcd(d[5]),.tm_sec=from_bcd(d[4])};
    if(t.tm_year<126 || t.tm_year>199 || t.tm_mon<0 || t.tm_mon>11 ||
       t.tm_mday<1 || t.tm_mday>31 || t.tm_hour<0 || t.tm_hour>23 ||
       t.tm_min<0 || t.tm_min>59 || t.tm_sec<0 || t.tm_sec>59)return 0;
    int day=t.tm_mday;
    time_t s=mktime(&t);
    return s>0 && day==t.tm_mday?s:0;
}
void clock_init(i2c_master_bus_handle_t bus,int64_t now){
    // 日历采用北京时间字段值，转换时只做一次 UTC+8 偏移。
    setenv("TZ","UTC0",1);tzset();
    i2c_device_config_t cfg={.dev_addr_length=I2C_ADDR_BIT_LEN_7,.device_address=0x51,.scl_speed_hz=400000};
    if(i2c_master_probe(bus,0x51,10)!=ESP_OK || i2c_master_bus_add_device(bus,&cfg,&rtc)!=ESP_OK){
        ESP_LOGW("clock","PCF85063 unavailable");return;
    }
    time_t t=read_rtc();
    if(t){
        offset_ms=(int64_t)t*1000-now/1000;
        struct timeval utc={.tv_sec=t-zone_ms/1000};
        settimeofday(&utc,NULL);
    }
    ClockTime c=clock_read(now);
    ESP_LOGI("clock","PCF85063 date=%d time=%06d",c.date,c.hms);
}
static void set_rtc(time_t s){
    if(!rtc || llabs((int64_t)read_rtc()-s)<=1)return;
    struct tm t;
    gmtime_r(&s,&t);
    uint8_t reg=0,ctrl;
    if(i2c_master_transmit_receive(rtc,&reg,1,&ctrl,1,8)!=ESP_OK)return;
    // 仅在必要时恢复计时与 24 小时模式。保留中断与负载电容设置。
    if(ctrl&0x22){
        uint8_t resume[]={0,ctrl&~0x32};
        if(i2c_master_transmit(rtc,resume,sizeof resume,8)!=ESP_OK)return;
    }
    uint8_t bytes[]={4,bcd(t.tm_sec),bcd(t.tm_min),bcd(t.tm_hour),bcd(t.tm_mday),
                     (uint8_t)t.tm_wday,bcd(t.tm_mon+1),bcd(t.tm_year-100)};
    bool ok=i2c_master_transmit(rtc,bytes,sizeof bytes,8)==ESP_OK && llabs((int64_t)read_rtc()-s)<=1;
    ESP_LOGI("clock","RTC sync=%s",ok?"verified":"failed");
}
#endif
bool clock_sync(const char *line,int64_t now){
    if(strncmp(line,"@TIME,",6) || strlen(line+6)!=13 || strspn(line+6,"0123456789")!=13)return false;
    int64_t utc=strtoll(line+6,NULL,10);
    if(utc<1767225600000LL || utc+zone_ms>=4102444800000LL)return false;
    offset_ms=utc+zone_ms-now/1000;
#ifdef ESP_PLATFORM
    set_rtc((utc+zone_ms+500)/1000);
#endif
    return true;
}
