/**
 * [INPUT]: 五步校准进度、个人档案预览、两位中文字条和珠峰整帧
 * [OUTPUT]: 460 像素玻璃内的菜单、分步纠偏、有效停留进度与存档确认
 * [POS]: 仅在个人校准时合成。触摸和存档交给 personal.c 与主循环
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "personal.h"
#include "labels.h"
#include <math.h>

enum { INK=0x0863, PANEL=0x10e6, BUTTON=0x21aa, IVORY=0xffdf, GOLDEN=0xfe90, FAINT=0xb61b };
static void box(uint16_t *f,int cy,int w,int h,int radius,int color){
    for(int y=-h/2;y<h/2;y++){
        int dy=(int)fmaxf(0,fabsf(y+.5f)-h/2+radius);
        int half=w/2-radius+(int)sqrtf(radius*radius-dy*dy);
        for(int x=230-half;x<230+half;x++)f[(cy+y)*STRIDE+x]=color;
    }
}
static void text(uint16_t *f,int cy,Label t,int c){
    for(int y=0;y<t.h;y++)for(int x=0;x<t.w;x++){
        int i=y*t.w+x;
        int a=(t.data[i/4]>>(6-2*(i%4)))&3;
        if(!a)continue;
        uint16_t *dst=f+(cy+y-t.h/2)*STRIDE+230-t.w/2+x;
        int d=*dst;
        int r=((c>>11)*a+(d>>11)*(3-a))/3;
        int g=(((c>>5)&63)*a+((d>>5)&63)*(3-a))/3;
        int b=((c&31)*a+(d&31)*(3-a))/3;
        *dst=(r<<11)|(g<<5)|b;
    }
}
static void button(uint16_t *f,int y,Label t,bool primary){
    box(f,y,326,54,17,primary?GOLDEN:BUTTON);
    text(f,y,t,primary?INK:IVORY);
}
void personal_draw(uint16_t *f,const Personal *u){
    if(u->page==MENU){
        box(f,230,374,390,30,PANEL);
        text(f,75,txt_fit_menu,IVORY);
        button(f,134,txt_fit_user,true);
        button(f,202,txt_fit_dock,false);
        button(f,270,txt_fit_axes,false);
        button(f,338,txt_fit_reset,false);
        text(f,393,txt_fit_cancel,FAINT);
    }else if(u->page==RESET_VIEW){
        box(f,230,370,236,28,PANEL);
        text(f,180,txt_fit_clear,IVORY);
        button(f,266,txt_fit_yes,true);
        text(f,322,txt_fit_cancel,FAINT);
    }else if(u->page==PREVIEW || u->page==CHECK_STAND){
        bool test=u->page==PREVIEW;
        box(f,262,306,72,22,PANEL);
        text(f,249,test?txt_fit_preview:txt_fit_placed,IVORY);
        text(f,275,txt_fit_cancel,FAINT);
        if(test)button(f,337,u->compare?txt_fit_mine:txt_fit_demo,false);
        button(f,400,test?txt_fit_keep:txt_fit_store,true);
    }else{
        bool stand=u->page==STAND;
        Label prompt=stand?txt_fit_place:u->page==FRONT?txt_fit_front:
            u->page==SIDE_A?txt_fit_left:u->page==SIDE_B?txt_fit_right:txt_fit_back;
        box(f,361,320,116,24,PANEL);
        text(f,331,prompt,IVORY);
        Label hint=txt_fit_still;
        switch(u->hint){
            case TURN_MORE:hint=txt_fit_wider;break;
            case TURN_OTHER:hint=txt_fit_other;break;
            case TURN_LESS:hint=txt_fit_less;break;
            case RETURN_FRONT:hint=txt_fit_again;break;
            case TILT_LESS:hint=txt_fit_level;break;
            default:break;
        }
        text(f,363,stand?txt_fit_wait:hint,GOLDEN);
        text(f,397,txt_fit_cancel,FAINT);
        int n=stand?1:5;
        float progress=u->stable/personal_dwell(u->page);
        if(stand && !u->moved)progress=fminf(progress,u->elapsed/3.f);
        for(int i=0;i<n;i++){
            int x0=110+240*i/n,width=240/n-4;
            float v=i<(int)u->page-FRONT&&!stand?1:!stand&&i>(int)u->page-FRONT?0:
                fminf(1,progress);
            for(int x=0;x<width;x++)for(int y=381;y<384;y++)
                f[y*STRIDE+x0+x]=x<width*v?GOLDEN:BUTTON;
        }
    }
}
