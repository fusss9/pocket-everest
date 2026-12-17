/**
 * [INPUT]: view_center.h 回程估计器、校准轴、加速度 g、角速度 °/s 及实际采样间隔
 * [OUTPUT]: 相对握姿的偏轴视角。珠峰按个人转幅和屏幕法线计算可逆视差。短停与变速横扫释放水平跟随。首秒横扫单独消去抬手余量。双向回程修复偏心。区分转腕和抬手，按回程证据修正临时正面。独立识别已记录支架的轻放与离座
 * [POS]: 六轴融合共用。仅 observe_update 启用放置回正与拿起跟随
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "everest.h"
#include <math.h>
#include <stddef.h>
#define RAD (0.01745329252f)
static Vec add(Vec a,Vec b,float k){return (Vec){a.x+k*b.x,a.y+k*b.y,a.z+k*b.z};}
static Vec scale(Vec a,float k){return (Vec){a.x*k,a.y*k,a.z*k};}
static float length(Vec a){return sqrtf(a.x*a.x+a.y*a.y+a.z*a.z);}
static Vec cross(Vec a,Vec b){
    return (Vec){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}
static Quat mul(Quat a,Quat b){
    return (Quat){
        a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,
        a.w*b.y+a.y*b.w+a.z*b.x-a.x*b.z,
        a.w*b.z+a.z*b.w+a.x*b.y-a.y*b.x,
        a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};
}
static Quat turn(Vec axis,float magnitude,float radians){
    const float k=sinf(.5f*radians)/magnitude;
    return (Quat){axis.x*k,axis.y*k,axis.z*k,cosf(.5f*radians)};
}
static Quat unit(Quat a){
    float k=1/sqrtf(a.x*a.x+a.y*a.y+a.z*a.z+a.w*a.w);
    return (Quat){a.x*k,a.y*k,a.z*k,a.w*k};
}
static float limit(float a,float max){return fmaxf(-max,fminf(max,a));}
static Vec board(Vec v,int axis){
    switch(axis){
    case 1:return (Vec){v.y,-v.x,v.z};
    case 2:return (Vec){-v.x,-v.y,v.z};
    case 3:return (Vec){-v.y,v.x,v.z};
    default:return v;
    }
}
void pose_center(Pose *p){
    p->origin=(Quat){-p->q.x,-p->q.y,-p->q.z,p->q.w};
    p->x=p->y=0;
}
// ---- 正面只由回正、拿起和确认放置改变。角度限幅不改原点。----
static void reset_grip(Observer *o){
    *o=(Observer){.profile=o->profile,.lifts=o->lifts,.calibrating=o->calibrating};
}
void observe_center(Observer *o,Pose *p){
    reset_grip(o);
    o->manual=true;
    pose_center(p);
}
static void clear_motion(Observer *o){
    o->impulse=(Vec){0};
    o->window=o->effort=o->arc=0;
}
static float separation(Vec a,Vec b){return length(add(a,b,-1));}
static void carry(Observer *o){
    o->grip_age=0;
    o->pitch_follow=o->pitch_arc=0;
    o->pickup=o->depart>0;
    o->phase=CARRY;
    o->brief=false;
    o->turn_time=o->turn_arc=0;
    o->age=o->settle=o->quiet=o->stable=o->depart=0;
    o->lifts++;
    clear_motion(o);
}
// ---- 识别落稳。重力只提供候选方向，竖放需要额外的搬动与落座证据。----
static bool placed(Observer *o,Vec a,float norm,float dt){
    float step=separation(o->prev,a),jump=fabsf(norm-o->previous_g);
    o->prev=a;
    o->previous_g=norm;
    float rate=o->speed;
    float jitter=o->profile.jitter;
    bool flat=a.z>.978f;
    float dock_gap=separation(a,o->profile.dock);
    bool recorded=length(o->profile.dock)>.98f;
    bool stand=dock_gap<.135f;
    bool vertical=fabsf(a.z)<.17f;
    // 样机 静置时偶发单帧约 8°/s。低速转动需要连续两帧，真实抬起仍走加速度通道。
    bool rotating=rate>12 || (rate>5 && o->rotating);
    o->rotating=rate>5;
    if(rotating){
        o->manual=false;
        o->moved=4;
    }else o->moved=fmaxf(0,o->moved-dt);
    if(jump>.065f && step<.7f && (rate<12 || jump>.4f*step))o->impact=3.4f;
    else o->impact=fmaxf(0,o->impact-dt);
    // 从别的倾角进入支撑面也能识别轻放。原地左右扫视不提供这项证据。
    if(fabsf(a.z)>.32f && separation(a,o->profile.dock)>.28f)o->away=4;
    else o->away=fmaxf(0,o->away-dt);
    // 已录入的支架不要求碰撞。离开约 9° 再回来，或在架上开机，可重新落座。
    if(recorded && dock_gap>.16f){
        o->dock_away+=dt;
        if(o->dock_away>=.12f)o->dock_armed=true;
    }else o->dock_away=0;
    // 未录入时只接受从其他倾角进入竖直的搬动。让桌面振动有时间消退。
    if(!recorded && !vertical)o->dock_armed=false;
    if(o->phase!=LANDING && o->phase!=PARKED && o->moved>0){
        if(stand && o->impact>0)o->dock_armed=true;
        if(!recorded && vertical && o->away>0)o->dock_armed=true;
    }
    bool desk=flat || ((vertical || stand) && o->moved>0 && (o->impact>0 || o->away>0));
    bool calm=rate<2.6f && step<.018f && jump<.022f;
    if(!calm || !desk || o->manual)o->stable=0;
    else o->stable+=dt;
    // 竖握时的周期性微动会重置计时。不要把手里停留当作落座。
    o->drift+=(rate-o->drift)*(1-expf(-dt/.075f));
    if(!flat && o->drift>fmaxf(.72f,fminf(1.f,jitter*.75f)))o->stable=0;
    if(o->phase==PARKED || o->phase==LANDING){
        // 短振可使相邻加速度差超过 0.05，仍贴近支撑方向。持续偏离两帧再离座。
        float delta=separation(a,o->support);
        bool leaving=rotating || jump>.065f || delta>.085f || (delta>.042f && o->displaced);
        o->displaced=delta>.042f;
        if(leaving){
            o->depart=o->phase==PARKED?1.5f:0;
            o->phase=ARMED_LIFT;
            o->stable=0;
            clear_motion(o);
            return false;
        }
        return true;
    }
    // 允许单帧噪声，持续移动或离开停靠范围则清空。支架证据不随时间到期。
    if(!o->dock_armed || (recorded?dock_gap>.08f:!vertical) || rotating || jump>.06f || step>.04f){
        o->dock_hold=0;
    }else if(calm && o->drift<1.35f){
        o->dock_hold+=dt;
    }else o->dock_hold=fmaxf(0,o->dock_hold-dt);
    if(o->stable<(flat?1.f:2.f) && o->dock_hold<(recorded?1.35f:2.4f))return false;
    o->dock_armed=o->displaced=false;
    o->dock_hold=0;
    o->manual=false;
    o->phase=LANDING;
    o->return_time=0;
    o->support=a;
    clear_motion(o);
    return true;
}
// ---- 换握时先抬手再减速。单纯转腕、单次触碰或只换高度都保留原视角。----
static bool regripped(Observer *o,float norm,float dt){
    if(o->phase!=WATCH && o->phase!=ARMED_LIFT){
        o->grip_age=0;
        return false;
    }
    if(!o->grip_age){
        if(o->phase!=ARMED_LIFT || fabsf(norm-o->rest_g)<fmaxf(.024f,o->rotation_g))return false;
        o->grip_start=o->up;
        o->grip_g=o->rest_g;
        o->push=o->brake=0;
    }
    o->grip_age+=dt;
    float delta=norm-o->grip_g;
    // 轻柔换握不包含急转腕。急转时的两段切向加速度也会先推后刹。
    if(o->speed>95 || o->grip_age>1.15f || dt>.08f || fabsf(delta)>.12f){
        o->grip_age=0;
        return false;
    }
    float span=fminf(dt,.035f);
    if(fabsf(delta)>fmaxf(.019f,o->rotation_g)){
        if(o->push*delta>=0){
            o->push+=copysignf(span,delta);
            o->brake=0;
        }else if(fabsf(o->push)>=.075f && o->grip_age>.2f){
            o->brake+=span;
        }else o->grip_age=0;
    }else if(fabsf(o->push)<.075f)o->grip_age=0;
    else if(o->brake<.065f)o->brake=0;
    // 等减速结束再比较倾角，避免线加速度伪装成俯仰变化。
    return o->grip_age>0 && o->brake>=.065f && fabsf(delta)<.016f &&
           o->speed<12 && separation(o->up,o->grip_start)>.245f;
}
// ---- 短停只提供候选。转动从第一帧透传，连续同向才退出搬动。----
// 没有停顿时，抬手前段要求更纯的水平转动。左右共用同一判据。
static bool turning(Observer *o,float dt){
    if(!o->pickup || dt>.08f || o->age<.30f)return false;
    Vec w=o->previous_rate;
    if(!o->turn_time)o->turn_pitch=fabsf(w.x)>fabsf(w.y);
    float axis=o->turn_pitch?w.x:w.y;
    bool short_stop=o->settle>=.05f && o->speed>=12;
    if(short_stop)o->brief=true;
    bool early=o->age<1.f;
    float dominance=early?.90f:.76f;
    // ---- 快速启动后允许同向变速。反向或失去主轴立即丢弃。----
    bool continuing=o->turn_time>0 && !o->brief && o->turn_time<.20f;
    float gate=continuing?15.f:(early?75.f:45.f);
    bool lateral=!o->turn_pitch && fabsf(w.y)>dominance*o->speed && fabsf(w.y)>gate;
    bool moving=o->brief && fabsf(axis)>.70f*o->speed &&
                (fabsf(axis)>32 || (fabsf(axis)>=12 && separation(o->up,o->support)>.32f));
    if(!moving && !lateral)return false;
    if(o->turn_arc*axis<0)return false;
    o->turn_arc+=axis*dt;
    o->turn_time+=dt;
    return true;
}
static float follow(Observer *o,Vec up,float norm,float dt){
    Vec world=scale(up,norm);
    float change=fabsf(norm-o->previous_g),rate=o->speed;
    if(o->calibrating)return 1;
    if(o->previous_g==0){
        o->previous_g=norm;o->prev=o->up;change=0;
        if(!o->manual && length(o->profile.dock)>.98f)o->dock_armed=true;
    }
    if(placed(o,o->up,norm,dt)){
        o->grip_age=0;
        o->baseline=world;
        o->rest_g=norm;
        if(o->phase==PARKED)return 0;
        // 每帧只吸收剩余角差的一部分。中途拿起可从当前角度继续。
        float t=o->return_time;
        o->return_time=fminf(1,t+dt*2);
        float u=o->return_time;
        if(u>=1){o->phase=PARKED;return 0;}
        return ((1-u)*(1-u)*(1+2*u))/((1-t)*(1-t)*(1+2*t));
    }
    // 仅在已确认放置之后，允许低推力、持续改变倾角的拿起动作。
    if(o->depart>0){
        o->depart-=dt;
        if(rate>4 && separation(o->up,o->support)>.32f)carry(o);
    }
    if(regripped(o,norm,dt))carry(o);
    if(o->phase==WATCH){
        if(rate<4 && change<.035f){
            o->baseline=add(o->baseline,add(world,o->baseline,-1),dt/(o->quiet+dt));
            o->quiet+=dt;
            if(o->quiet>=.42f){
                o->phase=ARMED_LIFT;
                o->rest_g=length(o->baseline);
            }
        }else o->quiet=0;
        return 1;
    }
    if(o->phase==ARMED_LIFT){
        Vec linear=add(world,o->baseline,-1);
        float acc=length(linear);
        // 离座已有支撑证据。手持时只让沿重力的抬手进入快速通道。
        // 转腕的切向与向心加速度也会积出冲量，不能单独证明换握。
        float vertical=(linear.x*o->baseline.x+linear.y*o->baseline.y+linear.z*o->baseline.z)/o->rest_g;
        bool start=o->depart>0 ? acc>=.042f && (fabsf(norm-o->rest_g)>=.027f || acc>=.095f)
                               : vertical>=fmaxf(.075f,o->rotation_g) && vertical>=.8f*acc;
        if(o->depart<=0 && !start && o->window)clear_motion(o);
        if(!o->window && !start){
            if(rate<4){
                o->baseline=add(o->baseline,linear,1-expf(-dt/.35f));
                o->rest_g=length(o->baseline);
                o->arc=0;
            }else if((o->arc+=rate*dt)>12){
                o->phase=WATCH;
                o->quiet=o->arc=0;
            }
            return 1;
        }
        if(!o->window)o->arc=0;
        o->window+=dt;
        o->arc+=rate*dt;
        if(acc>.036f){
            float span=fminf(dt,.04f);
            o->effort+=span;
            o->impulse=add(o->impulse,linear,span*fminf(1,.22f/acc));
        }
        // 缺少转动时，保留手持平移的视角。
        if(o->effort>=(o->depart>0?.065f:.085f) && length(o->impulse)>.005f && o->arc>5)carry(o);
        else if(o->window>.38f)clear_motion(o);
    }
    if(o->phase!=CARRY)return 1;
    o->age+=dt;
    bool familiar=separation(o->up,o->profile.neutral)<.20f;
    // ---- 离座后等第一次拿稳。原来的 2.2 秒上限会在抬手途中锁住正面。----
    // 手持换握沿用短窗口。持续晃动超过保护时间时释放跟随，不强行归零。
    bool paused=rate<12 && change<(o->pickup?.075f:.045f) && dt<.08f;
    bool sweep=turning(o,dt);
    if(!sweep){
        o->turn_time=o->turn_arc=0;
        o->brief=false;
    }
    o->settle=paused?o->settle+dt:0;
    // 抬手途中没有短停时，先透传，再用更长的同向角程确认横扫。
    bool early=!o->brief && o->age<1.f;
    float min_arc=o->brief?1.f:(early?6.f:4.f);
    bool release=sweep && o->turn_time>=(early?.08f:.05f) && fabsf(o->turn_arc)>=min_arc;
    if(sweep && !release && o->age<5)return 1;
    bool settled=o->age>.19f && o->settle>=(familiar?.14f:.19f);
    if(release || settled || o->age>=(o->pickup?5.f:2.2f)){
        bool lock=o->pickup && settled;
        // 同角度离架后握持。用掉离架冲击，避免把紧随的侧看判为回架。
        if((lock || release) && separation(o->up,o->support)<.135f){
            o->dock_armed=false;
            o->impact=o->away=o->stable=o->dock_hold=0;
        }
        o->recovery=(ViewRecovery){.enabled=o->pickup && !lock};
        o->pitch_follow=release && early && !o->turn_pitch ? .95f : 0;
        o->phase=WATCH;
        o->pickup=false;
        o->quiet=0;
        return lock?0:1;
    }
    return expf(-dt/(o->settle>0?.035f:.069f));
}
// ---- 从玻璃法线求两个方向的倾角。侧倾单独计算，避开俯仰极点的航向跳变。----
static Vec normal_angles(Quat r){
    return (Vec){
        asinf(limit(2*(r.w*r.x-r.y*r.z),1)),
        asinf(limit(2*(r.x*r.z+r.w*r.y),1)),
        asinf(limit(2*(r.x*r.y+r.w*r.z),1))};
}
Vec view_relative(Quat reference,Quat attitude){
    Quat inverse={-reference.x,-reference.y,-reference.z,reference.w};
    return scale(normal_angles(mul(inverse,attitude)),1/RAD);
}
static float bend(float x,float maximum,float comfort){
    float knee=maximum*.60f,width=maximum-knee;
    float extra=fabsf(x)-knee;
    if(extra<=0)return x;
    // 中心斜率保持 1。超过拐点后让左右各自的舒适转幅落在接近的显示位置。
    float factor=comfort>0?limit((30.f-comfort)/30.f,.55f):0;
    float travel=extra*(1+factor*extra/(width+extra));
    return copysignf(knee+width*travel/(width+travel),x);
}
// ---- 首秒横扫后沿参考系横轴消去抬手余量。玻璃法线的水平分量不变。----
// 慢速俯仰用同向角程识别。快转、首次停稳或离开观察状态立即交还控制。
static Quat follow_pitch(Observer *o,Quat r,float dt,float keep){
    float rate=o->previous_rate.x;
    if(fabsf(rate)>3 && fabsf(rate)>.70f*o->speed){
        if(o->pitch_arc*rate<0)o->pitch_arc=0;
        o->pitch_arc+=rate*dt;
    }else o->pitch_arc=0;
    float z=1-2*(r.x*r.x+r.y*r.y);
    if(o->phase!=WATCH || o->calibrating || keep<1 || dt>.08f || z<=.55f ||
       fabsf(rate)>32 || fabsf(o->pitch_arc)>.65f || o->quiet>.16f || o->pitch_follow<=dt){
        o->pitch_follow=0;
        return r;
    }
    o->pitch_follow-=dt;
    float y=2*(r.y*r.z-r.w*r.x);
    float theta=atan2f(y,z)*(1-expf(-dt/.07f));
    return mul(turn((Vec){1,0,0},1,theta),r);
}
static void project(Pose *p,float dt,Observer *o,float keep){
    Quat r=mul(p->origin,p->q);
    float pitch,yaw,roll;
    if(o){
        if(keep<1){
            if(r.w<0)r=(Quat){-r.x,-r.y,-r.z,-r.w};
            r=unit((Quat){r.x*keep,r.y*keep,r.z*keep,1+(r.w-1)*keep});
        }
        if(o->pitch_follow>0)r=follow_pitch(o,r,dt,keep);
        if(keep<1 || o->pitch_follow>0)
            p->origin=unit(mul(r,(Quat){-p->q.x,-p->q.y,-p->q.z,p->q.w}));
        Vec a=normal_angles(r);
        // 原点变化、放置和校准隔离各次握持。原始四元数保留给五步校准。
        if(o->calibrating || keep<1 || o->phase==CARRY || o->depart>0){
            view_center_reset(&o->correction);
            o->recovery=(ViewRecovery){0};
        }else{
            ViewPoint raw={a.y/RAD,a.x/RAD};
            ViewPoint shifted=view_recover(&o->recovery,raw,dt);
            ViewPoint corrected=view_center_step(&o->correction,shifted,dt);
            a.x=corrected.pitch*RAD;
            a.y=corrected.yaw*RAD;
        }
        pitch=bend(a.x,20*RAD,0);
        yaw=bend(a.y,25*RAD,a.y<0?o->profile.left:o->profile.right);
        roll=bend(a.z,10*RAD,0);
        o->angles=(Vec){pitch/RAD,yaw/RAD,roll/RAD};
    }else{
        pitch=limit(asinf(limit(2*(r.w*r.x-r.y*r.z),1)),20*RAD);
        yaw=limit(atan2f(2*(r.x*r.z+r.w*r.y),1-2*(r.x*r.x+r.y*r.y)),25*RAD);
        roll=limit(atan2f(2*(r.x*r.y+r.w*r.z),1-2*(r.x*r.x+r.z*r.z)),10*RAD);
    }
    float x=-tanf(yaw)/cosf(pitch),y=tanf(pitch);
    float u=limit((x*cosf(roll)+y*sinf(roll))/.54f,1);
    float v=limit((y*cosf(roll)-x*sinf(roll))/.445f,1);
    float k=1-expf(-dt/.017f);
    p->x+=(u-p->x)*k;
    p->y+=(v-p->y)*k;
}
void observe_update(Observer *o,Pose *p,const Cal *cal,Vec accel,Vec gyro,float dt){
    int axis=((int)lroundf(atan2f(-cal->ry-cal->dx,-cal->rx+cal->dy)/(90*RAD))+4)%4;
    if(axis!=p->axis || dt>.18f || dt<=0)*p=(Pose){.axis=axis};
    Vec a=board(accel,axis),w=board(gyro,axis);
    float norm=length(a);
    if(o&&!p->ready)reset_grip(o);
    if(norm<.35f){
        if(o){
            o->recovery=(ViewRecovery){0};
            view_center_reset(&o->correction);
            clear_motion(o);
            o->pitch_follow=o->pitch_arc=0;
            o->brief=false;
            o->turn_arc=o->turn_time=0;
            o->grip_age=o->stable=o->settle=o->quiet=0;
        }
        return;
    }
    a=scale(a,1/norm);
    if(!p->ready){
        if(length(w)>9 || fabsf(norm-1)>.17f || (p->count && length(add(p->mean,a,-1))>.028f)){
            p->count=0;p->bias=(Vec){0};return;
        }
        if(!p->count)p->mean=a;
        p->bias=add(p->bias,w,1);
        if(++p->count<36)return;
        p->bias=scale(p->bias,1.f/p->count);
        p->gravity=a;p->ready=true;p->q=(Quat){.w=1};pose_center(p);
        return;
    }
    Vec speed=add(w,p->bias,-1);
    p->mean=add(p->mean,add(a,p->mean,-1),1-expf(-dt/.11f));
    float rate=length(speed);
    // 用短时平均角速度区分同向慢转和静止噪声。实际积分保留原采样。
    p->trend=add(p->trend,add(speed,p->trend,-1),1-expf(-dt/.085f));
    p->still=rate<2.5f && length(p->trend)<(o?.22f:.50f) && length(add(p->mean,a,-1))<.009f?p->still+dt:0;
    if(p->still>.36f || (o && o->phase==PARKED && rate<2.6f && separation(o->support,a)<.02f)){
        p->bias=add(p->bias,speed,1-expf(-dt/2));
        // 静止时只学习零偏，避免重力修正继续拉动画面。
    }else if(rate>.001f){
        p->q=mul(p->q,turn(speed,rate,rate*RAD*dt));
    }
    Vec v={p->q.x,p->q.y,p->q.z};
    Vec up=add(a,cross(v,add(cross(v,a),a,p->q.w)),2);
    if(o){
        // 手腕到传感器按 22 cm 上界估计。角加速度和角速度均用弧度。
        // 半径内绕轴转动已能解释的推力，不作为换握起点。
        float alpha=separation(speed,o->previous_rate)*RAD/dt;
        o->previous_rate=speed;
        o->rotation_g=(.22f/9.80665f)*(alpha+rate*RAD*rate*RAD);
        o->up=a;o->speed=rate;
    }
    float keep=o?follow(o,up,norm,dt):1;
    Vec error=cross(up,p->gravity);
    float amount=length(error);
    if(o && o->phase==PARKED)p->gravity=up;
    if(keep>0 && p->still<=.36f && fabsf(norm-1)<.17f && amount>.003f && amount<.26f){
        p->q=mul(turn(error,amount,amount*dt*.85f),p->q);
    }
    p->q=unit(p->q);
    project(p,dt,o,keep);
}
void pose_update(Pose *p,const Cal *cal,Vec accel,Vec gyro,float dt){
    observe_update(NULL,p,cal,accel,gyro,dt);
}
