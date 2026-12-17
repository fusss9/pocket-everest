/**
 * [INPUT]: CST820 点位和板端微秒时钟、定点天气文本
 * [OUTPUT]: 双击事件、按实际帧间隔推进的可逆缓动曲线、海拔计数和已校验的峰顶数据
 * [POS]: 与主机测试共用，触摸松开才计一次点击
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "summit.h"
#include <stdio.h>
#include <math.h>
static int sq(int v){return v*v;}
bool double_tap(Tap *t,bool down,int x,int y,int64_t now){
    if(now<t->lockout)return false;
    if(down){
        if(!t->down){t->began=now;t->x=x;t->y=y;t->drag=false;}
        if(sq(x-t->x)+sq(y-t->y)>44*44)t->drag=true;
        t->down=true;
    }else if(t->down){
        t->down=false;
        if(t->drag || now-t->began>260000){t->released=0;return false;}
        int64_t gap=t->began-t->released;
        if(t->released && gap>=30000 && gap<=360000 &&
           sq(t->x-t->last_x)+sq(t->y-t->last_y)<=96*96){
            t->released=0;t->lockout=now+120000;return true;
        }
        t->released=now;t->last_x=t->x;t->last_y=t->y;
    }
    return false;
}
float zoom_tick(Zoom *z,float dt){
    float step=fminf(.06f,dt)/.56f;
    z->progress=fminf(1,fmaxf(0,z->progress+(z->close?step:-step)));
    float p=z->progress;
    if(p<.5f)z->rise=0;
    else if(z->close)z->rise=fminf(1.30f,z->rise+fminf(dt,.06f));
    return p*p*(3-2*p);
}
// 先让零点清晰出现，再快速爬升，在峰顶减速停住。
int altitude_cm(const Zoom *z){
    float t=fminf(1,fmaxf(0,(z->rise-.15f)/1.15f));
    return (int)lroundf(884886.f*t*(2-t));
}
bool weather_parse(const char *line,Weather *out){
    Weather w;
    char extra;
    if(sscanf(line,"@WX,%8d,%4d,%5d,%5d,%5d%c",&w.date,&w.hm,&w.temp,&w.pressure,&w.wind,&extra)!=5)return false;
    int m=w.date/100%100,d=w.date%100;
    if(w.date<20260101 || m<1 || m>12 || d<1 || d>31 || w.hm<0 || w.hm>2359 || w.hm%100>=60 ||
       w.temp< -1000 || w.temp>300 || w.pressure<1800 || w.pressure>5500 || w.wind<0 || w.wind>2000)return false;
    *out=w;return true;
}
