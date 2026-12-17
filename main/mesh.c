/**
 * [INPUT]: 偏轴观察点、相对视距、双层投影材质、体积云增量表或四时曝光、云透射率、蓝噪声和峰顶风场
 * [OUTPUT]: 逐行剔除全遮挡背景、逐顶点偏轴透视，按视线反投影随四季曝光更新的地形漫反射和接触阴影。圆角视锥求交、高精度天光、玻璃单线反射与圆角法线高光。预滤波地形保留四个子像素相位
 * [POS]: V11 至 V17.2 共用原生分辨率光栅器。几何和纹理常驻，运动不切换图像
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "mesh.h"
#include "noise.h"
#ifdef EVEREST_DAY
#include "day.h"
#include "esp_heap_caps.h"
#endif
#ifdef ESP_PLATFORM
#include "esp_timer.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
unsigned profile[2][6];
#define STAMP(i) do {unsigned now=esp_timer_get_time(); profile[core][i]+=now-started;started=now;}while(0)
#else
#define IRAM_ATTR
#define STAMP(i) ((void)0)
#endif
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { FP=65536 };
static inline int clip(int x,int a,int b){return x<a?a:x>b?b:x;}
static inline int ceil_px(float x){int i=(int)x;return i+(x>i);}
// 以 1/2 像素为步长预积分天光。每个深度保留十六种相位，量化留到目标像素。
enum { RAMP=768 };
// 低五位保留小数。金属与反光在同一次量化中共用屏幕相位。
static uint32_t alloy[2][128][16];
static inline uint32_t light_rgb(unsigned r,unsigned g,unsigned b){
    return (r<<21)|(g<<10)|b;
}
static inline uint16_t polish(uint32_t value){
    return ((value>>15)&0xf800)|((value>>10)&0x07e0)|((value>>5)&31);
}
static uint16_t sky[RAMP][16] __attribute__((aligned(16)));
#ifdef EVEREST_DAY
void mesh_day(int64_t now){day_update(now,sky,RAMP);}
#endif
static uint8_t phase[32*32];
static void rim_init(void);
static void rim_light(Camera *c,float x,float y);
static void sky_init(void){
    rim_init();
    for(int i=0;i<1024;i++){
        phase[i]=noise_rank[i]>>4;
    }
    for(int i=0;i<128;i++)for(int n=0;n<16;n++){
        float f=(n+.5f)/16;
        for(int k=0;k<2;k++){
            float r=i*(k?.094f:.088f);
            float g=i*(k?.239f:.223f);
            float b=i*(k?.15f:.142f);
            alloy[k][i][n]=light_rgb((r+f)*32,(g+f)*32,(b+f)*32);
        }
    }
    for(int i=0;i<RAMP;i++){
        // 先求连续天光，再将 RGB 三路余数分配到最终像素。分离通道阈值以减少亮度颗粒。
        float t=expf(-4.55f*fabsf(.47f-(i*.5f-56)/460.f));
        float haze=clip(i-506,0,228)/228.f;
        float r=.021f+.036f*t+.28f*haze,g=.026f+.266f*t+.29f*haze,b=.085f+.718f*t+.37f*haze;
        static const uint8_t order[16]={0,11,6,13,3,8,5,14,12,7,10,1,15,4,9,2};
        for(int n=0;n<16;n++){
            float f=(order[n]+.5f)/16;
            sky[i][n]=((int)(31*r+1-f)<<11)|((int)(63*g+f)<<5)|(int)(31*b+1-f);
        }
    }
}
bool mesh_load(Model *m,const void *data,size_t len,const uint16_t *rgb[SURFACES]){
    const uint16_t *p=data;
    int total=0,faces=0;
    for(int k=0;k<SURFACES;k++){
        if(len<4)return false;
        int count=p[0],n=p[1];
        size_t bytes=4+6*(count+n);
        total+=count;faces+=n;
        if(!count || !n || faces>MAX_LAND_FACES || total>MAX_POINTS || bytes>len)return false;
        Surface *s=m->layer+k;
        *s=(Surface){(const Point3 *)(p+2),(const Face *)(p+2+3*count),rgb[k],NULL,
                     count,n,k==LAND?1392:928,k==LAND?1392:320};
        for(int i=0;i<count;i++){
            Point3 a=s->p[i];
            if(a.x>=460 || a.y>=460 || (k==LEDGE&&a.y<300) || a.z>40346)return false;
        }
        for(int i=0;i<n*3;i++)if(p[2+3*count+i]>=count)return false;
        p+=bytes/2;len-=bytes;
    }
    if(len==0)sky_init();
    return len==0;
}
// --- 磨砂内壁只接收漫反射。采样场只存山色和云色，绝不包含盒壁边界 ---
#ifdef EVEREST_DAY
// 缩小漫反射采样表，给 Wi-Fi 留出内部内存。
enum { PROBE=56 };
#else
enum { PROBE=104 };
#endif
static uint32_t bounce[PROBE*PROBE];
static void irradiance(const Surface *s,uint32_t *out){
    // 装载时在纹理平面低通采样。以五个基准像素为间隔积分约 50 像素的邻域。
    for(int y=0;y<PROBE;y++)for(int x=0;x<PROBE;x++){
        unsigned r=0,g=0,b=0;
        for(int j=-5;j<=5;j++)for(int i=-5;i<=5;i++){
            int u=clip(x*460/PROBE+i*5,0,459);
            int v=clip(y*460/PROBE+j*5,0,459);
            int a=32-s->fog[v*460+u];
            if(!a)continue;
#ifdef EVEREST_DAY
            uint16_t rgb=day_color[s->rgb[(v*2+1)*s->width+u*2+1]];
#else
            uint16_t rgb=s->rgb[(v*3+1)*s->width+u*3+1];
#endif
            int w=(6-abs(i))*(6-abs(j))*a;
            r+=(rgb>>11)*w;g+=((rgb>>5)&63)*w;b+=(rgb&31)*w;
        }
        // 积分核权重之和为 36 的平方。金顶只保留微弱的暖色反光。
        float energy=.34f/1296;
        if(r>b)energy=(.34f-.19f*fminf(1,(r-b)/285000.f))/1296;
        out[y*PROBE+x]=light_rgb(r*energy,g*energy,b*energy);
    }
}
#ifdef EVEREST_DAY
// --- 四季各四时。开机按原积分核采样，变光时只混合两张小表。---
static uint32_t (*fields)[PROBE*PROBE];
void mesh_bake_light(const Surface *s,int key){
    if(!fields)fields=heap_caps_malloc(16*sizeof *fields,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    // 缓存不足时保留金属底色，避免锁死为晨光。
    if(fields)irradiance(s,fields[key]);
}
void mesh_mix_light(int a,int b,int w){
    if(!fields)return;
    if(!w || w==256){
        memcpy(bounce,fields[w?b:a],sizeof bounce);
        return;
    }
    // 各通道独立插值。保留低五位，等与金属底色相加后再量化。
    for(int i=0;i<PROBE*PROBE;i++){
        uint32_t x=fields[a][i],y=fields[b][i];
        unsigned r=(x>>21)*(256-w)+(y>>21)*w;
        unsigned g=((x>>10)&2047)*(256-w)+((y>>10)&2047)*w;
        unsigned blue=(x&1023)*(256-w)+(y&1023)*w;
        bounce[i]=light_rgb((r+128)>>8,(g+128)>>8,(blue+128)>>8);
    }
}
// --- 只在启动时提取不透明面片的轮廓。反向共享边抵消。 ---
typedef struct {uint16_t a,b;} Edge;
typedef struct {Edge e[128];int n;} Outline;
static Outline outlines[SURFACES];
Hidden hidden[SURFACES][VIEW];

static void outline(const Model *m,int k){
    const Surface *s=m->layer+k;
    Outline *o=outlines+k;
    o->n=0;
    for(int i=0;i<s->n;i++){
        if(k==LAND&&m->translucent[i])continue;
        Face f=s->faces[i];
        uint16_t v[]={f.a,f.b,f.c,f.a};
        for(int j=0;j<3;j++){
            int t=0;
            while(t<o->n&&(o->e[t].a!=v[j+1]||o->e[t].b!=v[j]))t++;
            if(t<o->n)o->e[t]=o->e[--o->n];
            else if(o->n<128)o->e[o->n++]=(Edge){v[j],v[j+1]};
            else {o->n=0;return;}
        }
    }
}
// 对每行找中心两侧最近的有向边。凹口或断面无法确认时保留背景。
static void hide_rows(const Projected *pts,int k){
    const Outline *o=outlines+k;
    Hidden *span=hidden[k];
    for(int y=0;y<VIEW;y++)span[y]=(Hidden){-16000,16000};
    for(int i=0;i<o->n;i++){
        Projected a=pts[o->e[i].a],b=pts[o->e[i].b];
        bool entering=a.y>b.y;
        if(entering){Projected tmp=a;a=b;b=tmp;}
        int y=clip(ceil_px(a.y),0,VIEW),stop=clip(ceil_px(b.y),0,VIEW);
        if(y==stop)continue;
        float dx=(b.x-a.x)/(b.y-a.y);
        for(;y<stop;y++){
            int x=ceil_px(a.x+(y-a.y)*dx);
            // 低位记录穿越方向。两端再向内退两像素。
            if(x<=VIEW/2){
                // 两条边落在同一像素时，按切点处理，放弃剔除。
                if(x*2==(span[y].lo&~1))span[y].lo=x*2;
                else if(x*2>span[y].lo)span[y].lo=x*2+entering;
            }else if(x*2==(span[y].hi&~1))span[y].hi=x*2+1;
            else if(x*2<span[y].hi)span[y].hi=x*2+entering;
        }
    }
    for(int y=0;y<VIEW;y++){
        int l=span[y].lo,r=span[y].hi;
        int a=clip((l>>1)+2,0,VIEW),b=clip((r>>1)-2,0,VIEW);
        span[y]=((l&1)&&!(r&1)&&r<16000&&b>a)?(Hidden){a,b}:(Hidden){0,0};
    }
}
#endif
// --- 纹理坐标固定。只需在加载时标记与透明像素相交的三角形 ---
void mesh_fog(Model *m,const uint8_t *fog){
    Surface *s=m->layer+LAND;
    s->fog=fog;
#ifndef EVEREST_DAY
    irradiance(s,bounce);
#endif
    for(int i=0;i<s->n;i++){
        Face f=s->faces[i];
        Point3 p[3]={s->p[f.a],s->p[f.b],s->p[f.c]};
        int l=459,r=0,t=459,b=0;
        for(int j=0;j<3;j++){
            int x=p[j].x,y=p[j].y;
            if(x<l)l=x;
            if(x>r)r=x;
            if(y<t)t=y;
            if(y>b)b=y;
        }
        bool blend=false;
        for(int y=t;y<=b && !blend;y++)
            for(int x=l;x<=r;x++)if(fog[y*460+x]){blend=true;break;}
        m->translucent[i]=blend;
        m->windy[i]=l<CLOUD_RIGHT && t<CLOUD_END &&
            ((r>=CLOUD_START && b>=CLOUD_TOP) || (r>=MIST_START && b>=CLOUD_SPLIT));
    }
#ifdef EVEREST_DAY
    for(int k=0;k<SURFACES;k++)outline(m,k);
#endif
}
// --- RGB565 双通道定点插值 ---
static inline uint32_t expand(uint16_t c){return ((unsigned)c|((unsigned)c<<16))&0x07e0f81fu;}
static inline uint16_t mix(uint16_t a,uint16_t b,int w){
    unsigned c=((expand(a)*(32-w)+expand(b)*w+0x02008010u)>>5)&0x07e0f81fu;
    return (uint16_t)(c|(c>>16));
}
// 3:2 面积重采样。源端 3 × 3 输出 2 × 2，滤掉超过采样频率的雪点。
void mesh_prefilter(const Surface *src,uint16_t *dst){
    for(int y=0;y<920;y++)for(int x=0;x<920;x++){
        const uint16_t *a=src->rgb+(y/2*3+1+(y&1))*src->width+x/2*3+1+(x&1);
        int u=(x&1)&&x<919?16:0,v=(y&1)&&y<919?16:0;
        dst[y*928+x]=mix(mix(a[0],a[1],u),mix(a[src->width],a[src->width+1],u),v);
    }
}
// 单一金属曲面沿纵深的反射响应。末端逐渐收暗进入后壁。
static inline float bell(float x){return 1.f/(1.f+x*x);}
static int IRAM_ATTR metal(float t,float key){
    float v=(24+42*key)*(1-.53f*t);
    v+=(8+6*key)*bell((t-.14f)*10)+(18+18*key)*bell((t-.84f)*18);
    return clip((int)(v*fminf(1.f,.48f+12*t)*fminf(1.f,.32f+(1-t)*6)),0,102);
}
static inline int probe_coord(float pixel){
    return clip((int)(pixel*(PROBE/460.f)+.5f),0,PROBE-1);
}
// --- 固定玻璃上的偏轴视锥。顶点从基准像素和真实纵深还原到盒内 ---
static const float eye=300.f*9.85f/22;
void IRAM_ATTR mesh_project(const Model *m,Camera *cam,float x,float y,float zoom){
    mesh_project_at(m,cam,x,y,zoom,1.f);
}

void IRAM_ATTR mesh_project_at(const Model *m,Camera *cam,float x,float y,float zoom,float distance){
    const int size=VIEW;
    cam->key_x=x;cam->key_y=y;
    cam->size=size;
    float dx=.54f*x*(1-.5f*zoom),dy=-.445f*y*(1-.5f*zoom);
    float near=eye*distance/sqrtf(1+dx*dx+dy*dy);
    float scale=(size/460.f)/(1-zoom*(246.f/460));
    float eye_offset_x=(230-87*zoom)*scale-.5f;
    float eye_offset_y=(230-14*zoom)*scale-.5f;
    float eye_x=dx*460/7*(22*7/(9.85f*40));
    float eye_y=dy*460/7*(22*7/(9.85f*40));
    // 与地形共用偏轴投影。缩放时在玻璃像素上重算天空，不放大已量化的纹理。
#ifdef EVEREST_DAY
    const float depth=2.76f,persp=1+depth/eye;
    float factor=(1+depth/near)/(persp*scale);
    summit_project(factor,230-eye_offset_x*factor-eye_x*depth/persp,230-eye_offset_y*factor-eye_y*depth/persp);
    for(int k=0;k<2;k++){
        float z=k?2.0f:6.15f;
        float q=1+z/eye,g=(1+z/near)/(q*scale);
        // 极小角度下透视缩放不足 1/8 像素，沿用连续采样，仍保留平移。
        if(fabsf(g-1)<.00025f)g=1;
        day_view(k,g,230-eye_offset_x*g-eye_x*z/q,230-eye_offset_y*g-eye_y*z/q);
    }
#endif
    cam->sky_step=(1+9.85f/near)/scale;
    cam->sky_x=230-eye_x*9.85f-eye_offset_x*cam->sky_step;
    cam->sky_y=230-eye_y*9.85f-eye_offset_y*cam->sky_step;
    for(int i=0;i<size;i+=8){
        float x0=(i+3.5f-eye_offset_x)*cam->sky_step-9.85f*eye_x;
        float d=(x0-107)*.006f;
        cam->sky_shift[i>>3]=(int)(31/(1+d*d)-14-x0*x0*.00021f);
    }
    rim_light(cam,x,y);
    cam->left=(16.2f-cam->sky_x)/cam->sky_step;
    cam->right=(443.8f-cam->sky_x)/cam->sky_step;
    cam->top=(16.2f-cam->sky_y)/cam->sky_step;
    cam->bottom=(443.8f-cam->sky_y)/cam->sky_step;
    // 将反射采样点沿当前观察射线反投影到山体平均深度。
    float gain=(1+4.1f/near)/((1+4.1f/eye)*scale);
    float bx=230-eye_offset_x*gain-eye_x*4.1f/(1+4.1f/eye);
    float by=230-eye_offset_y*gain-eye_y*4.1f/(1+4.1f/eye);
    for(int i=0;i<size;i++){
        bool left=i<size/2;
        float u=left?i/fmaxf(1,cam->left):(size-1-i)/fmaxf(1,size-1-cam->right);
        float v=left?i/fmaxf(1,cam->top):(size-1-i)/fmaxf(1,size-1-cam->bottom);
        cam->side[i]=metal(fminf(1,u),left?.72f+.16f*x:.44f-.22f*x);
        cam->cap[i]=metal(fminf(1,v),left?.24f-.14f*y:.7f+.15f*y);
        float u0=bx+i*gain,v0=by+i*gain;
        cam->rx[i]=probe_coord(u0);
        cam->ry[i]=PROBE*probe_coord(v0);
        float sign=left?1:-1;
        cam->mirror_x[i]=probe_coord(u0+sign*(66-37*fminf(u,1.f)+10*x*sign));
        cam->mirror_y[i]=PROBE*probe_coord(v0+sign*(52-30*fminf(v,1.f)-14*y*sign));
    }
    Projected *out=cam->screen;
    int index=0;
    if(m->layer[LAND].n)memset(cam->visible,0,sizeof cam->visible);
    for(int k=0;k<SURFACES;k++){
        const Surface *s=m->layer+k;
        Projected *base=out;
        for(int i=0;i<s->count;i++){
            const Point3 a=s->p[i];
            float z=a.z/4096.f,inv=scale*near/(near+z);
            float q=1+z/eye;
            *out++=(Projected){eye_offset_x+((a.x-229.5f)*q+eye_x*z)*inv,
                               eye_offset_y+((a.y-229.5f)*q+eye_y*z)*inv};
        }
#ifdef EVEREST_DAY
        hide_rows(base,k);
#endif
        // 用扫描线的半开区间分配三角形。每带按原顺序遍历置位项。
        for(int i=0;i<s->n;i++,index++){
            Face f=s->faces[i];
            float a=base[f.a].y,b=base[f.b].y,c=base[f.c].y;
            int lo=clip(ceil_px(fminf(a,fminf(b,c))),0,size);
            int hi=clip(ceil_px(fmaxf(a,fmaxf(b,c))),0,size);
            for(int j=lo/BAND_H;j*BAND_H<hi;j++)cam->visible[j][index>>5]|=1u<<(index&31);
        }
    }
#ifdef EVEREST_DAY
    for(int y=0;y<VIEW;y++){
        Hidden h=hidden[LEDGE][y],*bg=&hidden[LAND][y];
        if(h.hi>h.lo){
            bg->lo=bg->hi==0||h.lo<bg->lo?h.lo:bg->lo;
            if(h.hi>bg->hi)bg->hi=h.hi;
        }
    }
#endif
}
// --- 背面天光以八个原生像素为一组。相位固定在玻璃上，倾斜不滑动 ---
static inline void sky_span(uint16_t *row,const Camera *cam,int y,int lo,int hi,int base){
    // 每行覆盖八个阈值，避免暗部的误差集中在同一条扫描线上。
    int d=(y&1)*8;
    int x=lo;
    for(;x<hi && (x&7);x++)
        row[x]=sky[clip(base+cam->sky_shift[x>>3],0,RAMP-1)][d+(x&7)];
    for(;x+8<=hi;x+=8){
        const uint16_t *p=sky[clip(base+cam->sky_shift[x>>3],0,RAMP-1)]+d;
        memcpy(row+x,p,16);
    }
    for(;x<hi;x++)
        row[x]=sky[clip(base+cam->sky_shift[x>>3],0,RAMP-1)][d+(x&7)];
}
// --- 圆角内腔。每一深度截面都是圆角矩形，前后截面的圆心与半径线性变化 ---
static inline uint16_t side_color(const Camera *c,int x,int y,int n,int tint){
    return polish(alloy[1][c->side[x]+tint][n]+bounce[c->ry[y]+c->mirror_x[x]]);
}
static inline uint16_t top_color(const Camera *c,int x,int y,int n){
    return polish(alloy[0][c->cap[y]][n]+bounce[c->mirror_y[y]+c->rx[x]]);
}
static inline uint16_t contact(uint16_t rgb,int dist,int n){
    int a=clip(256-dist,0,256);
    return mix(rgb,0x0021,(a*a*22+(n<<12))>>16);
}
// 从靠近角落的两条边向内量距。只在墙面转弯处求射线与圆锥的交点。
static void IRAM_ATTR round_wall(const Camera *c,uint16_t *row,int y,int from,int to,int sign,
                       float capY,float backX,float backY,float radius,int tint){
    float dx=backX+radius-47.5f,dy=backY+radius-47.5f,dr=radius-45;
    float a=dx*dx+dy*dy-dr*dr;
    float qy=capY-47.5f;
    float key=sign>0?.72f+.16f*c->key_x:.44f-.22f*c->key_x;
    float top=y<230?.24f-.14f*c->key_y:.7f+.15f*c->key_y;
    const uint8_t *rank=phase+((y&31)<<5);
    // 弧面高光连续。横向隔四个像素采样法线，中间像素用两端的光照插值。
    int prev=-5;
    for(int u=from&~3;u<to;u+=4){
        int x=sign>0?u:459-u;
        float qx=u-47.5f;
        float b=qx*dx+qy*dy+45*dr;
        float g=qx*qx+qy*qy-45*45;
        float disc=b*b-a*g;
        if(disc<=0)continue;
        float root=sqrtf(disc);
        float t=b<0?g/(b-root):(b+root)/a;
        if(!(t>=0 && t<=1.001f))continue;
        float nx=t*dx-qx,ny=t*dy-qy;
        if(nx<=0 || ny<=0)continue;
        float side=nx/(nx+ny);
        int k=metal(t,side*key+(1-side)*top);
        int n=rank[x&31],w=clip((int)(side*32+.5f),0,32);
        uint16_t s=polish(alloy[1][k+tint][n]+bounce[c->ry[y]+c->mirror_x[x]]);
        uint16_t h=polish(alloy[0][k][n]+bounce[c->mirror_y[y]+c->rx[x]]);
        uint16_t color=mix(h,s,w);
        int npx=sign>0?1:-1;
        if(prev==u-4){
            uint16_t first=row[x-4*npx];
            row[x-3*npx]=mix(first,color,8);
            row[x-2*npx]=mix(first,color,16);
            row[x-npx]=mix(first,color,24);
        }
        row[x]=color;
        prev=u;
    }
}
void IRAM_ATTR mesh_room(const Camera *cam,uint16_t *dst,int first,int end){
    const float radius=27/cam->sky_step;
    for(int y=first;y<end;y++){
        float h=cam->sky_y+cam->sky_step*y;
        uint16_t *row=dst+(y-first)*VIEW;
        const uint8_t *rank=phase+((y&31)<<5);
        float capY=y<230?y:459-y,backY=y<230?cam->top:459-cam->bottom;
        float f=capY-backY;
        float r=clip((int)((radius-f)*256),0,(int)(radius*256))/256.f;
        float corner=radius-sqrtf(fmaxf(0,radius*radius-r*r));
        bool lid=f<0;
        float t=lid?fmaxf(0,capY-2.5f)/fmaxf(1,backY-2.5f):1;
        float left=2.5f+(cam->left-2.5f)*t+(lid?0:corner);
        float right=456.5f+(cam->right-456.5f)*t-(lid?0:corner);
        int lo=clip(ceil_px(left),0,VIEW),hi=clip(ceil_px(right),lo,VIEW);
        int lstop=lo,rstart=hi;
#ifdef EVEREST_DAY
        Hidden h0=hidden[LAND][y];
        int skip=clip(h0.lo,lo,hi),resume=clip(h0.hi,lo,hi);
        if(h0.lo==0&&h0.hi>=lo)lstop=0;
        if(h0.hi==VIEW&&h0.lo<=hi)rstart=VIEW;
#else
        int skip=lo,resume=lo;
#endif
        int tint=(int)(4*bell((h-215)/75));
        for(int x=0;x<lstop;x++)row[x]=side_color(cam,x,y,rank[x&31],tint);
        for(int x=rstart;x<VIEW;x++)row[x]=side_color(cam,x,y,rank[x&31],tint);
        if(lid){
            for(int x=lo;x<skip;x++)row[x]=top_color(cam,x,y,rank[x&31]);
            for(int x=resume;x<hi;x++)row[x]=top_color(cam,x,y,rank[x&31]);
        }else{
            if(skip>lo)sky_span(row,cam,y,lo,skip,(int)(2*h+112));
            if(resume<hi)sky_span(row,cam,y,resume,hi,(int)(2*h+112));
#ifdef EVEREST_DAY
            day_stars(row,cam,y,lo,hi);
#endif
        }
        if(capY<fmaxf(48,backY+radius)){
            // 先用圆心的高度与上切线约束可见深度区间，再取横坐标的保守界。
            float dy=backY+radius-47.5f;
            float begin=dy>0?fmaxf(0,(capY-47.5f)/dy):0;
            float finish=backY>2.5f?fminf(1,(capY-2.5f)/(backY-2.5f)):1;
            if(dy<0)finish=fminf(finish,(capY-47.5f)/dy);
            if(finish>=begin)for(int s=1;s>=-1;s-=2){
                float bx=s>0?cam->left:459-cam->right;
                float dx=bx+radius-47.5f;
                int start=clip((int)(2.5f+(bx-2.5f)*(bx>2.5f?begin:finish)),0,VIEW);
                int stop=clip(ceil_px(47.5f+dx*(dx>0?finish:begin)),0,VIEW);
                round_wall(cam,row,y,start,stop,s,capY,bx,backY,radius,tint);
            }
        }
        int vertical=(int)(fabsf(f)*(lid?38:16));
        int l=(int)(left*16),rr=(int)(right*16);
        if(vertical<256){
            for(int x=lo;x<hi;x++){
                int a=x*16-l,b=rr-x*16,side=a<b?a:b;
                row[x]=contact(row[x],!lid && side<vertical?side:vertical,rank[x&31]);
            }
        }
        if(!lid){
            for(int x=clip(lo-7,0,VIEW);x<lo;x++)row[x]=contact(row[x],(l-x*16)*3,rank[x&31]);
            for(int x=hi;x<clip(hi+7,0,VIEW);x++)row[x]=contact(row[x],(x*16-rr)*3,rank[x&31]);
            if(vertical>=256){
                int stop=clip(lo+16,lo,hi);
                for(int x=lo;x<stop;x++)row[x]=contact(row[x],x*16-l,rank[x&31]);
                for(int x=clip(hi-16,stop,hi);x<hi;x++)row[x]=contact(row[x],rr-x*16,rank[x&31]);
            }
        }
    }
}
// --- 盖板截面。圆弧距离与法线只在启动时计算，四个角共享同一张表 ---
enum { ARC=48, PROFILE=56, LEVELS=64 };
static uint8_t cut[2][ARC][ARC],normal_y[ARC][ARC],transmission[PROFILE];
static uint16_t coating[PROFILE][LEVELS];
static float gleam(float x,float width){
    return expf(-x*x/(width*width));
}
static void rim_init(void){
    for(int y=0;y<ARC;y++)for(int x=0;x<ARC;x++){
        float u=47.5f-x,v=47.5f-y;
        float r=sqrtf(u*u+v*v),d=45.f-r;
        normal_y[y][x]=(uint8_t)(32*v/(u+v)+.5f);
        for(int lower=0;lower<2;lower++){
            // 底部压边更深，沿圆角法线平滑收回到侧面厚度。
            float z=lower && d>0?d*(1-.32f*v*v/(r*r)):d;
            cut[lower][y][x]=clip((int)(z*4+8.5f),0,PROFILE);
        }
    }
    // 外沿只保留一条镜面高光。柔光从同一位置向内衰减。
    for(int i=0;i<PROFILE;i++){
        float d=i*.25f-2.f;
        float offset=d-.57f;
        float outer=gleam(offset,.65f);
        float falloff=gleam(offset,5.2f);
        float base=.08f+.018f*falloff;
        float f=fminf(1,fmaxf(0,(d-6.8f)/5.25f));
        transmission[i]=(uint8_t)(29*f*(2-f)+.5f);
        for(int k=0;k<LEVELS;k++){
            float key=k/63.f;
            float glow=outer*(.058f+.73f*key)+key*.063f*falloff;
            int r=clip((int)(31*(base+.86f*glow)+.5f),0,31);
            int g=clip((int)(63*(base*1.1f+.96f*glow)+.5f),0,63);
            int b=clip((int)(31*(base*1.36f+1.07f*glow)+.5f),0,31);
            coating[i][k]=(r<<11)|(g<<5)|b;
        }
    }
}

// 环境光在四条直边上的投影。宽光带与小亮斑随视角掠过不同位置。
static void rim_light(Camera *c,float x,float y){
    const float pos[4]={242+128*y-33*x,178-127*y-42*x,132+172*x-54*y,164+166*x+60*y};
    const float gain[4]={.81f+.25f*x,.53f-.29f*x,.65f-.30f*y,.83f+.26f*y};
    for(int k=0;k<4;k++){
        for(int i=0;i<VIEW;i+=4){
            float t=i-pos[k];
            float v=5+gain[k]*(31*bell(t/108)+25*bell(t/31)+12*bell((t+136)/48));
            int b=clip((int)(v+.5f),0,63);
            int a=i?c->glint[k][i-1]:b;
            for(int j=0;j<4;j++)c->glint[k][i+j]=(a*(3-j)+b*(j+1)+2)>>2;
        }
    }
    // 斜入射时圆角的法线指向光源。高光绕过拐角并逐渐过渡到直边。
    for(int k=0;k<4;k++){
        int sx=k&1?-1:1,sy=k&2?-1:1;
        float center=16+7*(sx*x-sy*y);
        float gain=(sx==sy?20:38)+10*(sx*x+sy*y);
        for(int j=0;j<=32;j++)
            c->spark[k][j]=(uint8_t)(gain*bell((j-center)/5.f)*(j*(32-j)/256.f)+.5f);
    }
}
static inline uint16_t pane(uint16_t pixel,int d,int light){
    int keep=transmission[d];
    uint16_t tint=coating[d][light];
    return keep?mix(tint,pixel,keep):tint;
}
void IRAM_ATTR mesh_rim(const Camera *c,uint16_t *dst,int first,int end){
    for(int y=first;y<end;y++){
        uint16_t *row=dst+(y-first)*ROW;
        int lower=y>=VIEW/2;
        int edge=clip(lower?VIEW-1-y:y,0,ARC-1);
        const uint8_t *dist=cut[lower][edge],*norm=normal_y[edge];
        const uint8_t *cap=c->glint[2+lower];
        int left=c->glint[0][y],right=c->glint[1][y];
        for(int i=0;i<ARC;i++){
            int d=dist[i];
            if(d==PROFILE)break;
            int j=VIEW-1-i,w=norm[i];
            int a=(left*(32-w)+cap[i]*w+16)>>5;
            int b=(right*(32-w)+cap[j]*w+16)>>5;
            row[i]=pane(row[i],d,clip(a+c->spark[2*lower][w],0,63));
            row[j]=pane(row[j],d,clip(b+c->spark[2*lower+1][w],0,63));
        }
        int d=dist[ARC-1];
        if(d<PROFILE){
            for(int i=ARC;i<VIEW-ARC;i++)row[i]=pane(row[i],d,cap[i]);
        }
    }
}
// --- 三角形扫描转换。仅在边界计算浮点数，像素内循环走定点增量 ---
typedef struct {float x,y,u,v;} Vertex;
static inline Vertex vertex(const Surface *s,const Projected *pts,int id,int layer){
    float k=s->width==1392?3:2;
    // 基准像素落在纹素中心。否则正中视角跨过零点时整面同时进位。
    float bias=k==3?1.f:0.f;
    return (Vertex){pts[id].x,pts[id].y,s->p[id].x*k+bias,(s->p[id].y-(layer==LEDGE?300:0))*k+bias};
}
static void IRAM_ATTR triangle(int size,const Surface *s,const uint8_t *fog,const Wind *wind,Vertex a,Vertex b,Vertex c,uint16_t *dst,int first,int end){
    if((b.x-a.x)*(c.y-a.y)<=(c.x-a.x)*(b.y-a.y))return;
    Vertex tmp;
    if(a.y>b.y){tmp=a;a=b;b=tmp;}
    if(b.y>c.y){tmp=b;b=c;c=tmp;}
    if(a.y>b.y){tmp=a;a=b;b=tmp;}
    int lo=clip(ceil_px(a.y),first,end),hi=clip(ceil_px(c.y),first,end);
    if(lo>=hi)return;
    float ac=1/(c.y-a.y),slope=(c.x-a.x)*ac;
    float fy=(b.y-a.y)*ac;
    float w=b.x-a.x-(c.x-a.x)*fy;
    if(fabsf(w)<.001f)return;
    float inv=FP/w;
    float ux=((b.u-a.u)-(c.u-a.u)*fy)*inv,vx=((b.v-a.v)-(c.v-a.v)*fy)*inv;
    float uy=((c.u-a.u)*FP-ux*(c.x-a.x))*ac;
    float vy=((c.v-a.v)*FP-vx*(c.x-a.x))*ac;
    const uint16_t *restrict rgb=s->rgb;
    int stride=s->width;
    int du=(int)fmaxf(-60000000,fminf(60000000,ux)),dv=(int)fmaxf(-60000000,fminf(60000000,vx));
    for(int half=0;half<2;half++){
        Vertex q=half?b:a,r=half?c:b;
        int y=half?clip(ceil_px(b.y),lo,hi):lo,stop=half?hi:clip(ceil_px(b.y),lo,hi);
        if(y>=stop)continue;
        float dx=(r.x-q.x)/(r.y-q.y);
        // 每行使用同一组端点。分带边界不会因累加误差出现一像素裂缝。
        for(;y<stop;y++){
            float line=a.x+(y-a.y)*slope,other=q.x+(y-q.y)*dx;
            int start=clip(ceil_px(w<0?other:line),0,size);
            int finish=clip(ceil_px(w<0?line:other),0,size);
            if(start>=finish)continue;
#ifdef EVEREST_DAY
            if(s->height==928&&start>=hidden[LEDGE][y].lo&&finish<=hidden[LEDGE][y].hi)continue;
#endif
            float u=a.u*FP+32768+(start-a.x)*ux+(y-a.y)*uy;
            float v=a.v*FP+32768+(start-a.x)*vx+(y-a.y)*vy;
            int tx=(int)u,ty=(int)v;
            uint16_t *out=dst+(y-first)*size;
#ifdef EVEREST_DAY
            // 在同一三角面内插值两次曝光。前脊留在近雾前方。

            if(s->height==928){
                if(!fog){
                    #pragma GCC unroll 4
                    for(int i=start;i<finish;i++,tx+=du,ty+=dv)
                        out[i]=day_color[rgb[(ty>>16)*928+(tx>>16)]];
                    continue;
                }
                for(int i=start;i<finish;i++,tx+=du,ty+=dv){
                    int alpha=fog[(ty>>17)*460+(tx>>17)];
                    if(alpha>=32)continue;
                    uint16_t c=day_color[rgb[(ty>>16)*928+(tx>>16)]];
                    out[i]=alpha?mix(c,out[i],alpha):c;
                }
            }else{
                for(int i=start;i<finish;i++,tx+=du,ty+=dv){
                    out[i]=ridge_color[rgb[(ty>>16)*stride+(tx>>16)]];
                }
            }
#else
            if(wind){
                // 用原三角形的纹理坐标查风场。两个相邻时刻只混合云的变化。
                for(int i=start;i<finish;i++,tx+=du,ty+=dv){
                    int x=tx>>17,y=ty>>17;
                    int idx=-1;
                    if((unsigned)(x-CLOUD_START)<CLOUD_WIDTH && (unsigned)(y-CLOUD_TOP)<CLOUD_SPLIT-CLOUD_TOP)
                        idx=(y-CLOUD_TOP)*CLOUD_WIDTH+x-CLOUD_START;
                    else if((unsigned)(x-MIST_START)<MIST_WIDTH && (unsigned)(y-CLOUD_SPLIT)<CLOUD_END-CLOUD_SPLIT)
                        idx=CLOUD_BANK+(y-CLOUD_SPLIT)*MIST_WIDTH+x-MIST_START;
                    uint16_t color=rgb[(ty>>16)*928+(tx>>16)];
                    int alpha;
                    if(idx>=0){
                        uint32_t sample=wind->frame[idx];
                        int n=phase[(y&31)*32+(i&31)];
                        uint32_t value=color+sample+wind->step[sample>>22][n];
                        alpha=(value>>16)&63;
                        color=(uint16_t)value;
                    }else alpha=fog?fog[y*VIEW+x]:0;
                    if(alpha<32)out[i]=alpha?mix(color,out[i],alpha):color;
                }
                continue;
            }
            if(fog && stride==928){
                for(int i=start;i<finish;i++,tx+=du,ty+=dv){
                    int index=(ty>>17)*460+(tx>>17);
                    int alpha=fog[index];
                    if(alpha==32)continue;
                    uint16_t c=rgb[(ty>>16)*928+(tx>>16)];
                    out[i]=alpha?mix(c,out[i],alpha):c;
                }
                continue;
            }
            if(fog){
                for(int i=start;i<finish;i++,tx+=du,ty+=dv){
                    int alpha=fog[((unsigned)ty>>16)/3*460+((unsigned)tx>>16)/3];
                    if(alpha==32)continue;
                    uint16_t c=rgb[(ty>>16)*stride+(tx>>16)];
                    out[i]=alpha?mix(c,out[i],alpha):c;
                }
                continue;
            }
            #pragma GCC unroll 4
            for(int i=start;i<finish;i++,tx+=du,ty+=dv){
                out[i]=rgb[(ty>>16)*stride+(tx>>16)];
            }
#endif
        }
    }
}
void IRAM_ATTR mesh_surface(const Model *m,const Camera *cam,uint16_t *dst,int first,int end){
#ifdef ESP_PLATFORM
    unsigned started=esp_timer_get_time(),core=xPortGetCoreID();
#endif

    STAMP(0);
    int offset=0;
    const Projected *pts=cam->screen;
    for(int k=0;k<SURFACES;k++){
        const Surface *s=m->layer+k;
#ifdef EVEREST_DAY
        day_bank(k,dst,first,end);
        summit_draw(k,dst,first,end);
#endif
        int limit=offset+s->n;
        for(int word=offset>>5;word*32<limit;word++){
            unsigned bits=0;
            for(int band=first/BAND_H;band*BAND_H<end;band++)bits|=cam->visible[band][word];
            while(bits){
                int index=word*32+__builtin_ctz(bits);
                bits&=bits-1;
                if(index<offset || index>=limit)continue;
                int i=index-offset;
                Face f=s->faces[i];
                const Wind *wind=k==LAND && cam->wind.frame && m->windy[i]?&cam->wind:NULL;
                triangle(cam->size,s,k==LAND && m->translucent[i]?s->fog:NULL,wind,vertex(s,pts,f.a,k),vertex(s,pts,f.b,k),vertex(s,pts,f.c,k),dst,first,end);
            }
        }
        STAMP(1+k);
        pts+=s->count;
        offset=limit;
    }
    STAMP(3);
}

void mesh_render(const Model *m,const Camera *cam,uint16_t *dst,int first,int end){
    mesh_room(cam,dst,first,end);
    mesh_surface(m,cam,dst,first,end);
    mesh_rim(cam,dst,first,end);
}
