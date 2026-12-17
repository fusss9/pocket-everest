/**
 * [INPUT]: 相对本次握持原点的玻璃法线角（度）和间隔（秒）
 * [OUTPUT]: view_center_step 返回双轴角。view_recover 在提前转腕后单次修复大偏差。view_center_reset 清除本次证据
 * [POS]: 无硬件依赖。位于六轴融合之后，个人曲线、透视与外推之前
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#pragma once
#include <stdbool.h>
#include <math.h>

typedef struct { float yaw,pitch; } ViewPoint;
typedef struct {
    ViewPoint prior,first,mean,last,center,offset;
    float dwell;
    unsigned returns;
    bool primed,armed,locked;
} ViewCenter;

static inline void view_center_reset(ViewCenter *c){
    *c=(ViewCenter){0};
}
static inline float view_distance(ViewPoint a,ViewPoint b){
    float x=a.yaw-b.yaw,y=a.pitch-b.pitch;
    return sqrtf(x*x+y*y);
}
static inline ViewPoint view_mix(ViewPoint from,ViewPoint to,float t){
    return (ViewPoint){from.yaw+t*(to.yaw-from.yaw),from.pitch+t*(to.pitch-from.pitch)};
}
// ---- 每趟只采一次。近处的单次停顿只临时消偏。两趟一致才更新本次握持的中心。----
static inline void view_return(ViewCenter *c){
    const ViewPoint zero={0};
    bool pair=c->returns && view_distance(c->mean,c->last)<2.5f;
    if(pair){
        ViewPoint target=view_mix(c->last,c->mean,.5f);
        c->center=view_mix(c->center,target,.30f);
        float r=view_distance(c->center,zero);
        if(r>2)c->center=view_mix(zero,c->center,2/r);
    }
    c->locked=pair || view_distance(c->mean,c->center)<=2;
    c->last=c->mean;
    c->returns++;
    c->armed=false;
    c->dwell=0;
}
// ---- 输入始终取未校正角，不能把自己的输出当作下一次观测。----
static inline ViewPoint view_center_step(ViewCenter *c,ViewPoint raw,float dt){
    if(!(dt>0 && dt<=.09f) || !isfinite(raw.yaw) || !isfinite(raw.pitch)){
        view_center_reset(c);
        return (isfinite(raw.yaw) && isfinite(raw.pitch))?raw:(ViewPoint){0};
    }
    float radius=view_distance(raw,c->center);
    if(radius>=8)c->armed=true;
    if(c->locked && view_distance(raw,c->last)>1.15f)c->locked=false;
    // 同时约束原始中心和修正中心，拒绝把逐次加大的侧看学成正面。
    if(c->armed && c->primed && radius<=4 && view_distance(raw,(ViewPoint){0})<=4 &&
       view_distance(raw,c->prior)<10*dt){
        // 防止把连续慢扫的路径当作一簇静止样本。
        if(c->dwell && view_distance(raw,c->first)>.42f)c->dwell=0;
        if(!c->dwell)c->first=raw;
        c->dwell+=dt;
        c->mean=view_mix(c->mean,raw,dt/c->dwell);
        if(c->dwell>=.14f)view_return(c);
    }else c->dwell=0;
    c->prior=raw;
    c->primed=true;
    // 锁定后只压低中心附近的细抖。离开时平滑释放本趟偏移。
    ViewPoint aim=c->locked?c->last:c->center;
    c->offset=view_mix(c->offset,aim,1-expf(-dt/.08f));
    ViewPoint out={raw.yaw-c->offset.yaw,raw.pitch-c->offset.pitch};
    if(c->locked){
        float u=fminf(1,fmaxf(0,(view_distance(raw,c->offset)-.36f)/.70f));
        out=view_mix((ViewPoint){0},out,u*u*(3-2*u));
    }
    return out;
}
// ---- 仅在离座时未拿稳就开始扫视的场合启用。每次握持至多修复一次。----
typedef struct {
    ViewPoint low,high,stop,aim,offset;
    float dwell,age;
    bool enabled,confirmed;
} ViewRecovery;

static inline ViewPoint view_recover(ViewRecovery *r,ViewPoint raw,float dt){
    if(!r->enabled)return raw;
    if(!(dt>0 && dt<=.09f) || !isfinite(raw.yaw) || !isfinite(raw.pitch)){
        *r=(ViewRecovery){0};
        return raw;
    }
    if(!r->confirmed){
        r->age+=dt;
        if(r->age>12){
            *r=(ViewRecovery){0};
            return raw;
        }
        // 维护最远的一对观察方向。单向侧停没有跨越原点的证据。
        float span=view_distance(r->low,r->high);
        float l=view_distance(raw,r->low),h=view_distance(raw,r->high);
        if(l>span && l>=h)r->high=raw;
        else if(h>span)r->low=raw;
        ViewPoint mid=view_mix(r->low,r->high,.5f);
        float radius=view_distance(raw,(ViewPoint){0});
        float dot=r->low.yaw*r->high.yaw+r->low.pitch*r->high.pitch;
        if(span<28 || dot>=0 || radius<=4 || radius>22 || view_distance(raw,mid)>3){
            r->dwell=0;
            return raw;
        }
        if(!r->dwell || view_distance(raw,r->stop)>.8f){
            r->stop=raw;
            r->dwell=0;
        }
        r->dwell+=dt;
        if(r->dwell<.30f)return raw;
        r->aim=view_mix(raw,r->stop,.5f);
        r->confirmed=true;
    }
    // 大偏差分帧消化，限制每秒移动的角度，避免跳回。
    float distance=view_distance(r->offset,r->aim);
    if(distance>.01f){
        float weight=fminf(1-expf(-dt/.14f),dt*36/distance);
        r->offset=view_mix(r->offset,r->aim,weight);
    }else r->offset=r->aim;
    return (ViewPoint){raw.yaw-r->offset.yaw,raw.pitch-r->offset.pitch};
}
