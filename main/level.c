/**
 * [INPUT]: 校准状态、字条和当前输出帧
 * [OUTPUT]: 按行带合成静置与回正提示、实时水平仪、步骤提示与结果反馈
 * [POS]: 单键校准页，仅绘图，不改 NVS
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "everest.h"
#include "labels.h"
#include <math.h>
#include <string.h>
enum { BG=0x0863, WHITE=0xffff, GOLD=0xfe70, MUTE=0x95ba, GREEN=0x668f, GRID=0x2a4c };
static uint16_t tint(int c,int a){
    return (((c>>11)*a/15)<<11)|((((c>>5)&63)*a/15)<<5)|((c&31)*a/15);
}
static void text_row(uint16_t *row,Label t,int j,int color){
    if(j<0 || j>=t.h)return;
    for(int i=0;i<t.w;i++){
        int v=t.data[(j*t.w+i)/2];
        int a=i%2?v&15:v>>4;
        if(a)row[(SCREEN-t.w)/2+i]=tint(color,a);
    }
}
static void label(uint16_t *f, int y,Label t,int color){
    for(int j=0;j<t.h;j++)text_row(f+(y+j-t.h/2)*STRIDE,t,j,color);
}
static void disc(uint16_t *f,int x,int y,int r,int c){
    for(int a=-r;a<=r;a++)for(int b=-r;b<=r;b++)
        if(a*a+b*b<=r*r)f[(y+a)*STRIDE+x+b]=c;
}
// ---- 静置和回正只覆盖 49 行。先合成到片内行带，再由 PPA 换序。----
void level_note_band(uint16_t *dst,int first,int end,int stride,LevelNote note){
    enum { Y=363, R=24 };
    if(note==NOTE_NONE || first>Y+R || end<=Y-R)return;
    Label t=note==NOTE_STILL?txt_stabilize:note==NOTE_ERROR?txt_failed:note==NOTE_SAVED?txt_done:txt_ok;
    int color=note==NOTE_STILL||note==NOTE_ERROR?GOLD:WHITE;
    for(int y=first<Y-R?Y-R:first;y<end && y<=Y+R;y++){
        uint16_t *row=dst+(y-first)*stride;
        int reach=(int)sqrtf(R*R-(y-Y)*(y-Y));
        for(int x=137-reach;x<=323+reach;x++)row[x]=BG;
        text_row(row,t,y-Y+t.h/2,color);
    }
}
void level_wait(uint16_t *f){
    level_note_band(f,0,SCREEN,STRIDE,NOTE_STILL);
}
void level_draw(uint16_t *f,const Motion *m,bool saved,bool error){
    if(m->stage==SCENE){
        level_note_band(f,0,SCREEN,STRIDE,error?NOTE_ERROR:saved?NOTE_SAVED:NOTE_OK);
        return;
    }
    for(int i=0;i<FRAME_SIZE/2;i++)f[i]=BG;
    label(f,58,txt_title,GOLD);
    if(!m->valid||m->stage==UNAVAILABLE){
        label(f,201,txt_lost,WHITE);label(f,255,txt_reconnect,MUTE);return;
    }
    for(int i=0;i<4;i++)disc(f,200+i*20,91,4,i<(int)m->stage?GOLD:GRID);
    label(f,125,m->stage==FLAT?txt_flat:m->stage==RIGHT?txt_right:m->stage==DOWN?txt_down:txt_check,WHITE);
    int color=m->ready?GREEN:GOLD;
    for(int y=-74;y<=74;y++)for(int x=-74;x<=74;x++){
        int d=y*y+x*x;
        if(d>74*74)continue;
        int c=d>71*71?GRID:0x10e5;
        if(x==0||y==0||(d>32*32&&d<34*34))c=GRID;
        if(d>70*70 && atan2f(x,-y)+3.141593f < fminf(1,m->steady/.32f)*6.28319f)c=color;
        f[(233+y)*STRIDE+230+x]=c;
    }
    float x=m->roll,y=m->pitch;
    if(m->stage==RIGHT){x=hypotf(m->smooth.x-m->draft.bx,m->smooth.y-m->draft.by);y=0;}
    if(m->stage==DOWN){
        float a=m->smooth.x-m->draft.bx,b=m->smooth.y-m->draft.by;
        x=m->draft.rx*a+m->draft.ry*b;
        y=fabsf(m->draft.rx*b-m->draft.ry*a);
    }
    float scale=62/fmaxf(.52f,hypotf(x,y));
    disc(f,230+lroundf(x*scale),233+lroundf(y*scale),10,color);
    label(f,332,m->stage==CHECK?txt_checkHint:m->stage==FLAT?txt_still:txt_hint,MUTE);
    label(f,367,m->stage==CHECK?txt_save:m->ready?txt_confirm:txt_level,color);
    label(f,402,txt_back,MUTE);
}
