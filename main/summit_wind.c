/**
 * [INPUT]: Blender 近脊覆盖率、plume.py 的平流图集和周期风场、太阳色和峰顶深度的偏轴投影
 * [OUTPUT]: 近脊色表、峰后旗云、贴脊雪雾和离散吹雪
 * [POS]: day.c 在帧前更新风场。mesh.c 按山体遮挡顺序合成两个深度
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "day.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>

enum { RIDGE=460*160, N=512*128, FLAKES=116, PW=176, PH=88, FRAMES=40 };
extern const uint8_t data[] asm("_binary_day_wind_bin_start");
extern const uint8_t data_end[] asm("_binary_day_wind_bin_end");
extern const uint8_t packed[] asm("_binary_day_plume_bin_start");
extern const uint8_t packed_end[] asm("_binary_day_plume_bin_end");
static const uint8_t *noise,*density,*now_cloud,*next_cloud;
static int gain0,gain1;
static int16_t rows[VIEW];
uint16_t ridge_color[4096];
static int crest[460];
static float gust,time_s,flag,frost;
static uint16_t sunlit;
static int u_scroll,v_scroll;
typedef struct {int16_t world,ridge,opacity;} Column;
static Column columns[VIEW];
typedef struct {int16_t x,y,alpha;} Flake;
static Flake flakes[FLAKES];
static int left,right,count,start_cloud,end_cloud,start_row,end_row;

static inline int bound(int v,int l,int h){return v<l?l:v>h?h:v;}
static inline float unit(float v){return fmaxf(0,fminf(1,v));}
static inline unsigned spread(unsigned c){return (c|(c<<16))&0x07e0f81fu;}
static inline uint16_t veil(unsigned c,unsigned a){
    unsigned m=((spread(c)*(32-a)+spread(sunlit)*a+0x02008010u)>>5)&0x07e0f81fu;
    return m|(m>>16);
}
void summit_init(uint16_t *tile,const uint8_t *mask){
    if(data_end-data!=RIDGE+N)abort();
    uint8_t *p=heap_caps_malloc(N,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!p)abort();
    memcpy(p,data+RIDGE,N);
    noise=p;
    if(packed_end-packed!=PW*PH*FRAMES/2)abort();
    uint8_t *buf=heap_caps_malloc(PW*PH*FRAMES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!buf)abort();
    for(int i=0;i<PW*PH*FRAMES/2;i++){
        buf[2*i]=packed[i]&15;
        buf[2*i+1]=packed[i]>>4;
    }
    density=buf;
    for(int x=0;x<460;x++){
        int y=0;
        while(y<460&&mask[460*y+x]>=16)y++;
        crest[x]=y;
    }
    for(int y=0;y<320;y++)for(int x=0;x<928;x++){
        uint16_t *c=tile+928*y+x;
        int cover=data[(y/2)*460+(x<920?x/2:459)];
        *c=cover*64+((*c>>5)&63);
    }
}
// 近脊蓝灰岩影保留 JPEG 亮度。分季覆盖率在表内合成。
void summit_wind(float t,float s,float a,float w,float light,uint16_t tint,int key){
    float spring=1-s-a-w;
    static int prev=-1;
    if(key!=prev){
        prev=key;
        int shade=(int)(100+156*light);
        for(int i=0;i<64;i++){
            float cover=(s*(i&3)+a*((i>>2)&3)+w*(i>>4))/3;
            int mul=152+104*spring+84*cover;
            int offset=(int)(cover*13*256);
            for(int j=0;j<64;j++){
                int y=((mul*j+offset)*shade+32768)>>16;
                int r=bound(y*39/100,0,31),g=bound(y,0,63),b=bound((y*62+200)/100,0,31);
                ridge_color[64*i+j]=(r<<11)|(g<<5)|b;
            }
        }
    }
    time_s=t;
    gust=.62f+.22f*sinf(.61f*t)+.16f*sinf(1.23f*t+.4f);
    flag=(.48f*spring+.14f*s+.30f*a+.98f*w)*(.74f+.26f*gust);
    frost=(.3f*spring+.05f*s+.15f*a+w)*(.61f+.39f*gust);
    sunlit=tint;
    u_scroll=(int)(t*18);
    v_scroll=(int)(t*2);
}
void summit_project(float step,float x,float y){
    float scale=1/step;
    left=bound((int)ceilf((146-x)*scale),0,VIEW);
    right=bound((int)ceilf((360-x)*scale),0,VIEW);
    start_cloud=bound((int)ceilf((184-x)*scale),left,right);
    end_cloud=right;
    start_row=bound((int)ceilf((31-y)*scale),0,VIEW);
    end_row=bound((int)ceilf((119-y)*scale),0,VIEW);
    float phase=time_s*4.8f;
    int frame=(int)floorf(phase);
    float f=phase-frame;
    frame=(frame%FRAMES+FRAMES)%FRAMES;
    now_cloud=density+frame*PW*PH;
    next_cloud=density+(frame+1)%FRAMES*PW*PH;
    gain0=(int)(flag*(1-f)*512+.5f);
    gain1=(int)(flag*f*512+.5f);
    for(int j=start_row;j<end_row;j++)rows[j]=bound((int)(y+j*step-31),0,PH-1)*PW;
    for(int i=left;i<right;i++){
        int u=bound((int)(x+i*step),146,359);
        columns[i]=(Column){u,(int)((crest[u]-y)*scale),
                (int)(frost*unit((u-146)*.037f)*unit((285-u)*.018f)*24)};
    }
    count=(int)(FLAKES*frost);
    for(int i=0;i<count;i++){
        unsigned h=(i+1)*2654435769u;
        float age=time_s*(.31f+.23f*((h>>16)&255)/255.f)+(h&1023)/1024.f;
        age-=floorf(age);
        int src=154+(int)((h>>11)%84);
        float u=src+age*(24+((h>>21)&63));
        float v=crest[src]+3-age*(35+((h>>9)&31))+age*age*39;
        flakes[i]=(Flake){(int)((u-x)*scale),(int)((v-y)*scale),
                          (int)(frost*43*age*(1-age))+1};
    }
}
void IRAM_ATTR summit_draw(int layer,uint16_t *dst,int first,int end){
    if(right<=left)return;
    if(!layer){
        int top=first>start_row?first:start_row;
        int stop=end<end_row?end:end_row;
        for(int j=top;j<stop;j++){
            uint16_t *p=dst+(j-first)*VIEW;
            const uint8_t *a=now_cloud+rows[j],*b=next_cloud+rows[j];
            for(int i=start_cloud;i<end_cloud;i++){
                int k=columns[i].world-184;
                if(k<0)continue;
                // 固定在场景内的细小量化阈值，避免云尾分层。
                int weight=(a[k]*gain0+b[k]*gain1+((k*113+rows[j]*7)&255))>>8;
                if(weight)p[i]=veil(p[i],weight);
            }
        }
        return;
    }
    for(int i=left;i<right;i++){
        const Column *c=columns+i;
        int x=c->world,ridge=c->ridge;
        if(x>285)break;
        if(!c->opacity||end<ridge-21||first>=ridge+13)continue;
        int top=first>ridge-21?first:ridge-21;
        int stop=end<ridge+13?end:ridge+13;
        for(int j=top;j<stop;j++){
            int v=(j+v_scroll)&127;
            int n=noise[v*512+((x-u_scroll*2)&511)];
            int a=bound(n-44-abs(j-ridge+4)*9,0,205)*c->opacity>>8;
            if(a>0){
                uint16_t *p=dst+(j-first)*VIEW+i;
                *p=veil(*p,a);
            }
        }
    }
    for(int k=0;k<count;k++){
        Flake f=flakes[k];
        if(f.y<first||f.y>=end||f.x<1||f.x>=VIEW)continue;
        uint16_t *p=dst+(f.y-first)*VIEW+f.x;
        *p=veil(*p,f.alpha);
    }
}
