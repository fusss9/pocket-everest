/**
 * [INPUT]: 以 g 为单位的加速度、样本间隔和按键释放事件
 * [OUTPUT]: 稳定性、板面轴向、归一化观察方向和待存档状态
 * [POS]: 纯 C 姿态逻辑，独立于显示与 NVS
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "everest.h"
#include <math.h>
/* Unity Mathf.SmoothDamp 的 C 版：临界阻尼，比一阶 EMA 更跟手也更不抖 */
static float smooth_damp(float cur,float target,float *vel,float st,float dt){
    const float omega=2.0f/st, x=omega*dt;
    const float e=1.0f/(1.0f+x+0.48f*x*x+0.235f*x*x*x);
    const float change=cur-target;
    const float temp=(*vel+omega*change)*dt;
    *vel=(*vel-omega*temp)*e;
    return target+(change+temp)*e;
}
static float det(Cal c){return c.rx*c.dy-c.ry*c.dx;}
bool cal_valid(const Cal *c){
    return c->version==1 && hypotf(c->bx,c->by)<.25f &&
        fabsf(hypotf(c->rx,c->ry)-1)<.02f && fabsf(hypotf(c->dx,c->dy)-1)<.02f &&
        fabsf(det(*c))>.84f && fabsf(c->roll)<1.5f && fabsf(c->pitch)<1.57f;
}
static float axis(float a,float limit){
    float t=fmaxf(0,(fabsf(a)-.014f)/(limit-.014f));   /* 0.8° 死区，小于它的晃动一律当静止 */
    return copysignf(fminf(1,t),a);
}
static void angles(const Cal *c,Vec v,float *r,float *d){
    float x=v.x-c->bx,y=v.y-c->by;
    float right=(c->dy*x-c->dx*y)/det(*c);
    float down=(c->rx*y-c->ry*x)/det(*c);
    *r=atan2f(right,hypotf(down,v.z));
    *d=atan2f(down,fmaxf(.008f,fabsf(v.z)));
}
void motion_update(Motion *m,Vec v,float dt){
    float len=sqrtf(v.x*v.x+v.y*v.y+v.z*v.z);
    if(!(len>.62f && len<1.42f)){
        m->valid=false;m->ready=false;m->steady=0;
        return;
    }
    if(!m->valid){m->smooth=m->anchor=v;m->vel=(Vec){0,0,0};}
    m->valid=true;
    /* 110 ms 临界阻尼：起步跟手、停下不反弹，比一阶 EMA 少一层拖尾 */
    m->smooth.x=smooth_damp(m->smooth.x,v.x,&m->vel.x,.11f,dt);
    m->smooth.y=smooth_damp(m->smooth.y,v.y,&m->vel.y,.11f,dt);
    m->smooth.z=smooth_damp(m->smooth.z,v.z,&m->vel.z,.11f,dt);
    if(hypotf(v.x-m->anchor.x,v.y-m->anchor.y)>.036f ||
       fabsf(v.z-m->anchor.z)>.04f || len<.79f || len>1.19f){
        m->anchor=v;m->steady=0;
    }else m->steady=fminf(.42f,m->steady+fminf(dt,.03f));
    const Cal *c=m->stage==CHECK?&m->draft:&m->active;
    angles(c,m->smooth,&m->roll,&m->pitch);
    // 右边压低，视线从左侧进入观察窗。下边压低，视线从上侧进入。
    m->x=-axis(m->roll-c->roll,.174533f);
    m->y=axis(m->pitch-c->pitch,.10472f);
    float u=m->smooth.x-m->draft.bx,w=m->smooth.y-m->draft.by;
    float mag=hypotf(u,w);
    m->ready=m->steady>=.32f && fabsf(m->smooth.z)>.10f;
    if(m->stage==FLAT)m->ready &= hypotf(m->smooth.x,m->smooth.y)<.22f;
    if(m->stage==RIGHT || m->stage==DOWN)m->ready &= mag>.29f && mag<.91f;
    if(m->stage==DOWN)m->ready &= fabsf(m->draft.rx*w-m->draft.ry*u)>.86f*mag;
    if(m->stage==CHECK)m->ready=cal_valid(&m->draft);
}
bool motion_key(Motion *m,bool held){
    if(held){
        if(m->stage==SCENE || m->stage==UNAVAILABLE){
            m->draft=(Cal){.version=1};m->stage=FLAT;
        }else m->stage=SCENE;
        m->ready=false;m->steady=0;
        return false;
    }
    if(!m->valid)return false;
    /* FLAT/RIGHT/DOWN 是"摆好姿势再按"，不要求提前稳住；SCENE 和 CHECK 仍需 ready */
    if((m->stage==SCENE || m->stage==CHECK) && !m->ready) return false;
    Cal *b=&m->draft;
    float u=m->smooth.x-b->bx,w=m->smooth.y-b->by;
    float mag=hypotf(u,w);
    m->ready=false;m->steady=0;
    switch(m->stage){
    case SCENE:
        if(fabsf(m->roll)>=1.5f||fabsf(m->pitch)>=1.57f)return false;
        m->active.roll=m->roll;m->active.pitch=m->pitch;
        m->x=m->y=0;return true;
    case FLAT:b->bx=m->smooth.x;b->by=m->smooth.y;m->stage=RIGHT;break;
    case RIGHT:b->rx=-u/mag;b->ry=-w/mag;m->stage=DOWN;break;   /* 压的是左边，取反存成"右"方向 */
    case DOWN:b->dx=u/mag;b->dy=w/mag;m->stage=CHECK;break;
    case CHECK:
        if(!cal_valid(b))return false;
        m->active=*b;m->stage=SCENE;return true;
    default:break;
    }
    return false;
}
