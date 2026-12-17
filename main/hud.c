/**
 * [INPUT]: 换季提示、峰顶帧或片内行带、天气估算、北京时间、海拔厘米、透明度、固定蓝噪声与 labels.h 的 4 位字形
 * [OUTPUT]: 暗幕按通道保留八位小数。按可见行合成山名、海拔计数、三项天气、滚动时钟和模型时刻
 * [POS]: 主机与板端共用 RGB565 合成，无字体解析或堆分配
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "summit.h"
#include "labels.h"
#ifdef EVEREST_DAY
#include "day.h"
#endif
#include "noise.h"
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
enum { ICE=0xe73e, GOLD=0xfe70, WHITE=0xffff, NIGHT=0x0843 };
static inline uint16_t blend(uint16_t old,unsigned fg,int a){
    uint32_t x=(old|((uint32_t)old<<16u))&0x07e0f81fU;
    uint32_t y=(fg|(fg<<16u))&0x07e0f81fU;
    uint32_t c=(((32-a)*x+a*y)>>5)&0x07e0f81fU;
    return (uint16_t)(c|(c>>16));
}
typedef struct {uint16_t *data;int first,end,stride;} Canvas;
static void clipped(Canvas *f,int x,int y,Label t,unsigned color,int alpha,int top,int bottom){
    if(top<f->first)top=f->first;
    if(bottom>f->end)bottom=f->end;
    x-=t.w/2;y-=t.h/2;
    for(int r=y<top?top-y:0;r<t.h && y+r<bottom;r++)for(int i=0;i<t.w;i++){
        unsigned b=t.data[(r*t.w+i)/2];
        int a=(i%2?b&15:b>>4);
        if(!a)continue;
        uint16_t *p=f->data+(y+r-f->first)*f->stride+x+i;
        *p=blend(*p,color,(a*alpha+7)/15);
    }
}
static void label(Canvas *f,int x,int y,Label t,unsigned color,int alpha){
    clipped(f,x,y,t,color,alpha,0,SCREEN);
}
// 等宽数字固定小数点。数字进位时，单位和其他列不会左右抖动。
static void altitude(Canvas *f,int cm,int a){
    int metres=cm/100;
    char buf[24];
    if(metres>=1000)snprintf(buf,sizeof buf,"%d,%03d.%02d",metres/1000,metres%1000,cm%100);
    else snprintf(buf,sizeof buf,"%d.%02d",metres,cm%100);
    int width=0;
    for(int pass=0;pass<2;pass++){
        int x=230-(width+34)/2;
        for(const char *s=buf;*s;s++){
            int k=*s==','?14:*s=='.'?11:*s-'0';
            int step=k>=10?10:19;
            if(pass)label(f,x+step/2,80,*digits31[k],GOLD,a);
            else width+=step;
            x+=step;
        }
        if(pass)label(f,x+20,80,txt_metre,GOLD,a);
    }
}
static void clock_row(Canvas *f,ClockTime t,int a){
    if(!t.date){label(f,230,405,txt_noTime,ICE,a);return;}
    label(f,137,405,txt_tz,ICE,a);
    char stamp[32];
    snprintf(stamp,sizeof stamp,"%04d/%02d/%02d",t.date/10000,t.date/100%100,t.date%100);
    for(int i=0;i<10;i++)label(f,185+i*10,405,*digits15[stamp[i]=='/'?13:stamp[i]-'0'],ICE,a);
    int s=t.hms/10000*3600+t.hms/100%100*60+t.hms%100;
    int prev=(s+86399)%86400;
    float u=t.ms>=160?1.f:t.ms/160.f;
    int shift=(int)(20*u*u*(3-2*u)+.5f);
    for(int i=0;i<3;i++){
        int div=i==0?3600:i==1?60:1;
        int x=294+i*26;
        if(i)label(f,x-8,405,*digits15[12],WHITE,a);
        for(int j=0;j<2;j++,x+=10){
            int n=(s/div%60)/(j?1:10)%10,old=(prev/div%60)/(j?1:10)%10;
            if(old==n || shift>=20)label(f,x,405,*digits15[n],WHITE,a);
            else{
                clipped(f,x,405-shift,*digits15[old],WHITE,a,395,415);
                clipped(f,x,425-shift,*digits15[n],WHITE,a,395,415);
            }
        }
    }
}
static void number(Canvas *f,int x,int y,const char *s,int small,int a){
    const Label *const *font=small?digits15:digits28;
    int width=0;
    for(int k=0;k<2;k++){
        for(const char *p=s;*p;p++){
            if(*p==' '){if(!k)width+=4;else x+=4;continue;}
            const char *chars="0123456789-.:/";int i=strchr(chars,*p)-chars;
            Label t=*font[i];
            int advance=t.w-7;
            if(!k)width+=advance;
            else{label(f,x+advance/2,y,t,small?ICE:WHITE,a);x+=advance;}
        }
        x-=width/2;
    }
}
static void value(Canvas *f,int x,int n,int valid,int a){
    char buf[18];
    snprintf(buf,sizeof buf,"%s%d.%d",n<0?"-":"",abs(n)/10,abs(n)%10);
    number(f,x,370,valid?buf:"--",0,a);
}
void hud_band(uint16_t *dst,int first,int end,int stride,const Hud *hud){
#ifdef EVEREST_DAY
    if(daylight_frame.show_season && first<251 && end>209){
        Canvas c={dst,first,end,stride};
        for(int y=first;y<end;y++){
            int h=abs(y-230);
            if(h>20)continue;
            int span=52+(int)sqrtf(401-h*h);
            for(int x=230-span;x<=230+span;x++){
                uint16_t *p=dst+(y-first)*stride+x;
                *p=blend(*p,NIGHT,26);
            }
        }
        const Label *const seasons[]={&txt_yearAuto,&txt_spring,&txt_summer,&txt_autumn,&txt_winter};
        label(&c,230,230,*seasons[daylight_frame.pick],GOLD,32);
    }
#endif
    int a=hud->opacity;
    if(a<=0 || (first>=110 && end<=282))return;
    Canvas area={dst,first,end,stride},*f=&area;
    const Weather *w=&hud->weather;
    bool fresh=hud->fresh;
    for(int y=first<282?282:first;y<end;y++){
        // 暗幕在各通道原始亮度上插值。用互补阈值舍入最终颜色，暗色也有连续的行均值。
        unsigned shade=((y<374?(y-282)*27*256/92:27*256+(y-374)*256/24)*a+512)>>10;
        unsigned keep=256-shade;
        const uint8_t *noise=noise_rank+((y&31)<<5);
        uint16_t *row=dst+(y-first)*stride;
        for(int x=0;x<SCREEN;x++){
            unsigned c=row[x],n=noise[x&31];
            unsigned r=(c>>11)*keep+(NIGHT>>11)*shade+n;
            unsigned g=((c>>5)&63)*keep+((NIGHT>>5)&63)*shade+(255-n);
            unsigned b=(c&31)*keep+(NIGHT&31)*shade+n;
            row[x]=((r>>8)<<11)|((g>>8)<<5)|(b>>8);
        }
    }
    label(f,230,45,txt_peakName,WHITE,a);
    if(first<110)altitude(f,hud->height_cm,a);
    if(first<=45 && end>45)for(int i=0;i<36;i++){
        for(int sign=-1;sign<=1;sign+=2){
            uint16_t *p=dst+(45-first)*stride+230+sign*(79+i);
            *p=blend(*p,GOLD,(36-i)*a/36);
        }
    }
    if(end<310)return;
    if(first<389){
        int pos[]={107,230,353};
        Label metric[]={txt_temperature,txt_pressure,txt_wind};
        for(int i=0;i<3;i++)label(f,pos[i],337,metric[i],GOLD,a);
        for(int x=168;x<300;x+=123)for(int y=333;y<383;y++){
            if(y<first || y>=end)continue;
            uint16_t *p=dst+(y-first)*stride+x;*p=blend(*p,ICE,a/4);
        }
        value(f,pos[0],w->temp,w->date,a);
        value(f,pos[1],w->pressure,w->date,a);
        value(f,pos[2],w->wind,w->date,a);
    }
    if(end<389)return;
    ClockTime time=hud->time;
    clock_row(f,time,a);
    if(w->date){
        char stamp[36];
        if(fresh && time.date==w->date)
            snprintf(stamp,sizeof stamp,"%02d:%02d",w->hm/100,w->hm%100);
        else
            snprintf(stamp,sizeof stamp,"%02d/%02d  %02d:%02d",w->date/100%100,w->date%100,w->hm/100,w->hm%100);
        int offset=strchr(stamp,'/')?28:0;
        label(f,164-offset,429,txt_source,ICE,a*3/4);
        label(f,248-offset,429,fresh?txt_estimate:txt_cached,fresh?ICE:GOLD,a*3/4);
        number(f,313,429,stamp,1,a*3/4);
    }else label(f,230,429,txt_waiting,ICE,a);
}
void hud_draw(uint16_t *dst,const Weather *w,bool fresh,int a,ClockTime time,int height_cm){
    hud_band(dst,0,SCREEN,STRIDE,&(Hud){*w,time,a,height_cm,fresh});
}
