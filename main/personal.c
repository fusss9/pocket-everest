/**
 * [INPUT]: 机身重力方向、未限幅四元数、角速度、接触事件与个人档案
 * [OUTPUT]: 按玻璃朝向分步校准、支架方向均值、抖动量及预览草稿，拒绝错误方向和损坏存档
 * [POS]: 珠峰个人校准状态机，主循环提交档案，personal_draw 只读进度
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "personal.h"
#include <math.h>
#include <stdlib.h>

static float norm(Vec a){return sqrtf(a.x*a.x+a.y*a.y+a.z*a.z);}
static float distance3(Vec a,Vec b){return norm((Vec){a.x-b.x,a.y-b.y,a.z-b.z});}
static bool unit_or_empty(Vec v){
    float n=norm(v);
    return n==0 || fabsf(n-1)<.02f;
}
bool profile_valid(const ViewProfile *v){
    if(v->version!=1 || !unit_or_empty(v->neutral) || !unit_or_empty(v->dock))return false;
    if(!(v->jitter>=0 && v->jitter<=10))return false;
    if(norm(v->neutral)==0)return v->left==0 && v->right==0;
    return v->left>=7 && v->left<=72 && v->right>=7 && v->right<=72;
}
static void enter(Personal *u,Page page){
    u->page=page;
    u->stable=u->elapsed=u->noise=0;
    u->hint=HOLD_STILL;
    u->dock_sum=(Vec){0};
    u->delay=page>=SIDE_A && page<=BACK_B?.08f:.22f;
}
void personal_open(Personal *u,Observer *o){
    *u=(Personal){.original=o->profile,.draft=o->profile,.blocked=true};
    u->draft.version=1;
    o->calibrating=true;
    enter(u,MENU);
}
void personal_close(Personal *u,Observer *o,Pose *p,bool commit){
    o->profile=commit?u->draft:u->original;
    o->calibrating=false;
    observe_center(o,p);
    // 保存时常已在架上。即使没有新的拿起动作也要进入放置状态。
    if(commit && u->page==CHECK_STAND)o->dock_armed=true;
    *u=(Personal){0};
}
// ---- 按下和松开须落在同一小块区域。长按实体键由主循环统一取消。----
Edit personal_touch(Personal *u,Observer *o,Pose *p,bool down,int x,int y){
    if(!u->page)return STAY;
    if(u->blocked){u->blocked=down;return STAY;}
    if(down){
        if(!u->contact){u->x=x;u->y=y;u->contact=true;}
        if(abs(x-u->x)>24 || abs(y-u->y)>24){u->blocked=true;u->contact=false;}
        return STAY;
    }
    if(!u->contact)return STAY;
    u->contact=false;
    x=u->x;y=u->y;
    if(x<55 || x>405 || u->delay>0)return STAY;
    switch(u->page){
    case MENU:
        if(y>=106 && y<=162 && p->ready){
            observe_center(o,p);enter(u,FRONT);
        }else if(y>=174 && y<=230 && p->ready){
            u->start=o->up;u->moved=false;enter(u,STAND);
        }else if(y>=242 && y<=298)return AXES;
        else if(y>=310 && y<=366)enter(u,RESET_VIEW);
        break;
    case PREVIEW:
        if(y>=307 && y<=366){
            u->compare=!u->compare;
            o->profile=u->compare?(ViewProfile){0}:u->draft;
            u->delay=.2f;
        }else if(y>=376 && y<=434 && profile_valid(&u->draft))return STORE_VIEW;
        break;
    case CHECK_STAND:
        if(y>=376 && y<=434 && profile_valid(&u->draft))return STORE_VIEW;
        break;
    case RESET_VIEW:
        if(y>=235 && y<=302){u->draft=(ViewProfile){.version=1};return STORE_VIEW;}
        break;
    default:break;
    }
    return STAY;
}
// ---- 两次斜看与相邻两次正面配对。按实际方向保存，允许用户理解的左右相反。----
static float side(Quat a,Quat b,Quat c){
    return (view_relative(a,b).y+view_relative(c,b).y)*.5f;
}
static void finish(Personal *u,Observer *o,Pose *p){
    Quat *q=u->sample;
    float a=side(q[0],q[1],q[2]),b=side(q[2],q[3],q[4]);
    Vec v={0};
    for(int i=0;i<3;i++){
        v.x+=u->up[i].x;v.y+=u->up[i].y;v.z+=u->up[i].z;
    }
    float n=norm(v);
    u->draft.neutral=(Vec){v.x/n,v.y/n,v.z/n};
    u->draft.jitter=u->jitter/3;
    u->draft.left=-fminf(a,b);u->draft.right=fmaxf(a,b);
    o->profile=u->draft;
    observe_center(o,p);
    enter(u,PREVIEW);
}
// ---- 回程看玻璃法线，允许手指换握产生的侧倾。小转幅须走完大半回程。----
float personal_dwell(Page page){
    if(page==STAND)return 1.2f;
    if(page==FRONT)return .5f;
    return page==SIDE_A || page==SIDE_B?.26f:.32f;
}
static FitHint target(const Personal *u,Quat q){
    int i=u->page-FRONT;
    if(!i || u->page==STAND)return HOLD_STILL;
    Quat center=u->sample[i<=2?0:2];
    Vec a=view_relative(center,q);
    if(i%2){
        if(fabsf(a.x)>24 || fabsf(a.z)>38)return TILT_LESS;
        if(fabsf(a.y)<10)return TURN_MORE;
        if(i==3 && a.y*view_relative(u->sample[0],u->sample[1]).y>=0)return TURN_OTHER;
        return fabsf(a.y)>65?TURN_LESS:HOLD_STILL;
    }
    float excursion=fabsf(view_relative(center,u->sample[i-1]).y);
    if(fabsf(a.y)>fminf(12,.45f*excursion) || fabsf(view_relative(u->sample[0],q).y)>15)
        return RETURN_FRONT;
    if(fabsf(a.x)>15 || fabsf(a.z)>30)return TILT_LESS;
    return HOLD_STILL;
}
static void unstable(Personal *u){
    u->stable=u->noise=0;
    u->dock_sum=(Vec){0};
}
void personal_update(Personal *u,Observer *o,Pose *p,float dt){
    if(!u->page)return;
    u->delay=fmaxf(0,u->delay-dt);
    bool stand=u->page==STAND;
    if(!stand && (u->page<FRONT || u->page>BACK_B))return;
    if(!p->ready || dt>.18f || dt<=0){
        if(!stand){enter(u,FRONT);u->jitter=0;}
        unstable(u);
        return;
    }
    if(stand && (distance3(o->up,u->start)>.08f || o->speed>16))u->moved=true;
    u->elapsed+=dt;
    FitHint hint=target(u,p->q);
    u->hint=u->elapsed>.55f?hint:HOLD_STILL;
    bool still=o->speed<(stand?3.f:10.f) && u->delay==0 && !u->contact;
    if(!still || hint!=HOLD_STILL || (u->stable>0 && norm(view_relative(u->anchor,p->q))>(stand?1.5f:3.f))){
        unstable(u);
        return;
    }
    if(!u->stable)u->anchor=p->q;
    u->stable+=dt;
    u->noise+=o->speed*dt;
    if(stand){
        u->dock_sum.x+=o->up.x*dt;
        u->dock_sum.y+=o->up.y*dt;
        u->dock_sum.z+=o->up.z*dt;
    }
    if(u->stable<personal_dwell(u->page))return;
    if(stand){
        if(!u->moved && u->elapsed<3)return;
        float n=norm(u->dock_sum);
        if(n<.9f*u->stable){unstable(u);return;}
        u->draft.dock=(Vec){u->dock_sum.x/n,u->dock_sum.y/n,u->dock_sum.z/n};
        enter(u,CHECK_STAND);
        return;
    }
    int i=u->page-FRONT;
    u->sample[i]=p->q;
    if(i%2==0){
        u->up[i/2]=o->up;
        u->jitter+=u->noise/u->stable;
        observe_center(o,p);
    }
    if(i==4)finish(u,o,p);
    else enter(u,(Page)(u->page+1));
}
