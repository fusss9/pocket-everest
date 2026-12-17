/**
 * [INPUT]: V18.2 短停与连续横扫、可选四段实测 CSV 和双轴临时中心、个人校准和旧场景共用的 pose.c，合成的重力、加速度与陀螺序列
 * [OUTPUT]: 变速转腕、分轴跟随、双向修复、实测回放、绕腕转动、慢扫、回程收敛、限幅、离座首停、轻柔换握、斜看停留、孤立尖峰、放置、握持、可逆回程、短暂停留、回程偏差、支架重入、五步采样、档案与越界反向、纯转腕、搬动、误触、重连与手动回正断言
 * [POS]: 独立于面板的主机测试。与 check.c 一起保护旧场景的行为
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "main/personal.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
static const Cal cal={.version=1,.ry=1,.dx=1};
static const Vec rest={1,0,0},bias={-2,-1,.3125f};
typedef struct {Pose pose;Observer o;float dt;} Run;
static void tick(Run *r,Vec a,Vec w){
    observe_update(&r->o,&r->pose,&cal,a,w,r->dt);
    assert(fabsf(r->o.angles.y)<25.01f && fabsf(r->o.angles.x)<20.01f);
}
static void yaw(Run *r,float seconds,float degrees,float accel){
    int n=lroundf(seconds/r->dt);
    Vec w=bias;w.x+=degrees/(n*r->dt);
    for(int i=0;i<n;i++)tick(r,(Vec){1+accel,0,0},w);
}
// ---- 样机 平放约 0.89 g。转腕时叠加固定在机身上的加速度零偏。----
static void desk_trace(float dt){
    Run r={.dt=dt};
    Vec flat={-.034f,-.052f,.885f};
    for(int i=0;i<170;i++)tick(&r,flat,bias);
    assert(r.pose.ready && r.o.phase==PARKED && fabsf(r.o.rest_g-.887f)<.005f);
    for(int i=0;i<lroundf(120/dt);i++){
        Vec warm=bias;warm.x+=i*dt*.009f;
        tick(&r,flat,warm);
    }
    assert(r.o.phase==PARKED && fabsf(r.o.angles.y)<.01f);
    for(int i=0;i<lroundf(12/dt);i++)tick(&r,flat,bias);
    // 回放平放时的孤立陀螺尖峰。连续转动正常唤醒。
    Vec spike=bias;spike.z+=8.1f;
    tick(&r,flat,spike);
    tick(&r,flat,bias);
    assert(r.o.phase==PARKED && fabsf(r.o.angles.y)<.01f);
    Run slow_turn=r;
    tick(&slow_turn,flat,spike);
    tick(&slow_turn,flat,spike);
    assert(slow_turn.o.phase==ARMED_LIFT);
    Run bump=r;
    bump.dt=.095f;
    tick(&bump,(Vec){-.034f,-.052f,1.20f},bias);
    bump.dt=dt;
    for(int i=0;i<50;i++)tick(&bump,flat,bias);
    assert(!bump.o.lifts);
    Run wrist=r;
    observe_center(&wrist.o,&wrist.pose);
    for(int i=0;i<60;i++)tick(&wrist,flat,bias);
    int n=lroundf(1.f/dt);
    Vec w=bias;w.y-=65/(n*dt);
    Run gentle=r;
    for(int i=1;i<=n;i++){
        float t=i*65.f/n*.0174532925f;
        tick(&gentle,(Vec){sinf(t)-.034f,-.052f,cosf(t)-.115f},w);
        tick(&wrist,(Vec){sinf(t)-.034f,-.052f,cosf(t)-.115f},w);
    }
    assert(gentle.o.lifts==1);
    assert(!wrist.o.lifts && wrist.o.angles.x>17);
    for(int i=0;i<lroundf(.15f/dt);i++)tick(&r,(Vec){-.034f,-.052f,1.025f},bias);
    assert(!r.o.lifts);
    for(int i=0;i<170;i++)tick(&r,flat,bias);
    assert(!r.o.lifts && r.o.phase==PARKED);
}
static void replay(float dt){
    desk_trace(dt);
    Run r={.dt=dt};
    yaw(&r,2,0,0);
    assert(r.pose.ready&&r.o.phase==ARMED_LIFT);
    Run side=r;
    yaw(&side,.5f,15,0);
    yaw(&side,60,0,0);
    assert(fabsf(side.o.angles.y-15)<.02f && !side.o.lifts);
    tick(&side,(Vec){1.4,0,0},bias);
    yaw(&side,.8f,0,0);
    assert(!side.o.lifts && fabsf(side.o.angles.y-15)<.02f);
    for(int j=-1;j<=1;j+=2)for(int deg=40;deg<=90;deg+=10){
        Run over=r;
        yaw(&over,1,j*deg,0);
        yaw(&over,.3f,0,0);
        float before=over.pose.x;
        yaw(&over,dt,-j,0);
        assert(!over.o.lifts && (over.pose.x-before)*j>.0001f);
        yaw(&over,1,j*(1-deg),0);
        yaw(&over,.7f,0,0);
        assert(fabsf(over.o.angles.y)<.2f);
    }
    Run slow=r;
    yaw(&slow,5,2,0);
    assert(slow.o.angles.y>1.7f && slow.o.angles.y<2.2f);
    printf("%.1f Hz reversible +/-40..90, slow 2 -> %.2f degrees\n",1/dt,slow.o.angles.y);
    for(int i=0;i<lroundf(.5f/dt);i++)
        tick(&side,(Vec){1,i*dt<.1f?.13f:i*dt>.4f?-.13f:0,0},bias);
    yaw(&side,3,0,0);
    assert(fabsf(side.o.angles.y-15)<.4f && !side.o.lifts);
    for(int j=0;j<2;j++){
        yaw(&r,.15f,12,.14f);
        yaw(&r,.42f,47,0);
        yaw(&r,.15f,10,-.14f);
        assert(r.o.phase==CARRY);
        yaw(&r,.9f,0,0);
        printf("lift %u residual %.3f deg\n",r.o.lifts,r.o.angles.y);
        assert(r.o.lifts==(unsigned)j+1 && fabsf(r.o.angles.y)<.3f);
        yaw(&r,.45f,-12,0);
        yaw(&r,1,0,0);
        assert(fabsf(r.o.angles.y+12)<.35f);
    }
    observe_center(&r.o,&r.pose);
    assert(!r.pose.x&&!r.pose.y&&!r.o.angles.y);
    observe_update(&r.o,&r.pose,&cal,rest,bias,.3f);
    assert(!r.pose.ready && r.o.phase==WATCH);
    yaw(&r,2,0,0);
    assert(r.pose.ready&&fabsf(r.pose.x)<.01f);
    // 绕屏幕横轴做纯旋转。重力随实际姿态变化，不触发拿起。
    for(int sign=-1;sign<=1;sign+=2){
        Run pitch={.dt=dt};
        Vec a={0,0,sign};
        for(int i=0;i<100;i++)tick(&pitch,a,bias);
        observe_center(&pitch.o,&pitch.pose);
        for(int i=0;i<50;i++)tick(&pitch,a,bias);
        int n=lroundf(1/dt);
        Vec w=bias;w.y-=65/(n*dt);
        for(int i=1;i<=n;i++){
            float t=i*65.f/n*.0174532925f;
            tick(&pitch,(Vec){sign*sinf(t),0,sign*cosf(t)},w);
        }
        assert(!pitch.o.lifts && pitch.o.angles.x>17);
        float peak=pitch.o.angles.x;
        w.y=bias.y+1/dt;
        tick(&pitch,(Vec){sign*.898794f,0,sign*.438371f},w);
        assert(pitch.o.angles.x<peak);
    }
}
// ---- 真实按钮坐标和实际五步自动采样。相邻正面允许小误差。----
static Edit press(Run *r,Personal *u,int y){
    for(int i=0;i<45;i++)personal_update(u,&r->o,&r->pose,r->dt);
    personal_touch(u,&r->o,&r->pose,false,0,0);
    personal_touch(u,&r->o,&r->pose,true,230,y);
    return personal_touch(u,&r->o,&r->pose,false,0,0);
}
static void pause_at(Run *r,Personal *u,float degrees){
    yaw(r,.5f,degrees,0);
    for(int i=0;i<lroundf(1.3f/r->dt);i++){
        tick(r,rest,bias);
        personal_update(u,&r->o,&r->pose,r->dt);
    }
}
static void calibration(float dt){
    Run r={.dt=dt};
    Personal u={0};
    yaw(&r,3,0,0);
    personal_open(&u,&r.o);
    assert(press(&r,&u,134)==STAY && u.page==FRONT);
    pause_at(&r,&u,0);assert(u.page==SIDE_A);
    pause_at(&r,&u,-26);assert(u.page==BACK_A);
    pause_at(&r,&u,25);assert(u.page==SIDE_B);
    pause_at(&r,&u,-18);assert(u.page==SIDE_B);
    pause_at(&r,&u,56);assert(u.page==BACK_B);
    pause_at(&r,&u,-37);assert(u.page==PREVIEW);
    assert(profile_valid(&u.draft) && fabsf(u.draft.left-25.5f)<.1f && fabsf(u.draft.right-37.5f)<.1f);
    press(&r,&u,337);assert(!r.o.profile.version);
    assert(press(&r,&u,400)==STORE_VIEW);
    personal_close(&u,&r.o,&r.pose,true);
    ViewProfile copy=r.o.profile;
    assert(profile_valid(&copy));
    copy.left=NAN;assert(!profile_valid(&copy));
    observe_center(&r.o,&r.pose);
    assert(r.o.profile.left>25);
    personal_open(&u,&r.o);
    press(&r,&u,202);
    for(int i=0;i<lroundf(5/dt);i++){
        tick(&r,rest,bias);personal_update(&u,&r.o,&r.pose,dt);
    }
    assert(u.page==CHECK_STAND && press(&r,&u,400)==STORE_VIEW);
    personal_close(&u,&r.o,&r.pose,true);
    assert(r.o.profile.dock.y>.99f);
    personal_open(&u,&r.o);
    press(&r,&u,338);assert(u.page==RESET_VIEW);
    personal_close(&u,&r.o,&r.pose,false);
    assert(r.o.profile.dock.y>.99f);
    personal_open(&u,&r.o);
    press(&r,&u,338);assert(press(&r,&u,266)==STORE_VIEW);
    personal_close(&u,&r.o,&r.pose,true);
    assert(!r.o.profile.left && !r.o.profile.dock.y);
    personal_open(&u,&r.o);
    assert(press(&r,&u,270)==AXES);
    static uint16_t frame[FRAME_SIZE/2];
    for(int i=MENU;i<=RESET_VIEW;i++){
        u.page=(Page)i;
        personal_draw(frame,&u);
    }
}
static void landing(float dt){
    Run r={.dt=dt};
    yaw(&r,3,0,0);
    yaw(&r,.45f,15,0);
    yaw(&r,10,0,0);
    assert(fabsf(r.o.angles.y-15)<.1f && r.o.phase==ARMED_LIFT);
    // 竖着放下。先运动，再有着地脉冲。
    yaw(&r,.25f,-5,0);
    tick(&r,(Vec){1.11f,0,0},bias);
    yaw(&r,2.34f,0,0);
    assert(r.o.phase==LANDING && r.o.angles.y>0);
    Run abort=r;
    float current=abort.o.angles.y;
    yaw(&abort,dt,1,0);
    assert(abort.o.phase!=LANDING && fabsf(abort.o.angles.y-current-1)<.1f);
    yaw(&r,1,0,0);
    assert(r.o.phase==PARKED && fabsf(r.o.angles.y)<.01f);
    observe_center(&r.o,&r.pose);
    yaw(&r,2,0,0);
    assert(r.o.phase==ARMED_LIFT);
    // 支架和手持方向可能相同。单纯绕重力轴转动不应吸附。
    r.o.profile.dock=(Vec){0,1,0};
    yaw(&r,.4f,15,0);
    yaw(&r,10,0,0);
    assert(r.o.phase==ARMED_LIFT && fabsf(r.o.angles.y-15)<.1f);
}
// ---- 第四步短停、第五步回偏。右侧不可被左侧重复填入。----
static void return_trip(float dt){
    Run r={.dt=dt};
    Personal u={0};
    yaw(&r,3,0,0);
    personal_open(&u,&r.o);
    press(&r,&u,134);
    pause_at(&r,&u,0);
    pause_at(&r,&u,-25);
    pause_at(&r,&u,25);
    pause_at(&r,&u,-19);
    assert(u.page==SIDE_B && u.hint==TURN_OTHER && u.stable==0);
    yaw(&r,.55f,44,0);
    for(int i=0;i<lroundf(.38f/dt);i++){
        tick(&r,rest,bias);
        personal_update(&u,&r.o,&r.pose,dt);
    }
    assert(u.page==BACK_B);
    pause_at(&r,&u,0);
    assert(u.page==BACK_B && u.hint==RETURN_FRONT);
    pause_at(&r,&u,-16);
    assert(u.page==PREVIEW && profile_valid(&u.draft));
    personal_close(&u,&r.o,&r.pose,false);
    assert(!r.o.profile.version);
}
// ---- 重力向量沿板轴变换。先离架，再从容放回。全程没有碰撞和快速旋转。----
static void stand_return(float dt){
    Run r={.dt=dt};
    Vec dock={.6f,0,.8f};
    r.o.profile=(ViewProfile){.version=1,.dock={0,.6f,.8f}};
    for(int i=0;i<lroundf(4/dt);i++)tick(&r,dock,bias);
    assert(r.o.phase==PARKED);
    observe_center(&r.o,&r.pose);
    for(int i=0;i<lroundf(6/dt);i++)tick(&r,rest,bias);
    assert(r.o.phase!=PARKED && r.o.dock_armed);
    for(int i=0;i<lroundf(4/dt);i++)tick(&r,dock,bias);
    assert(r.o.phase==PARKED && fabsf(r.o.angles.y)<.01f && fabsf(r.o.angles.x)<.01f);
    assert(!r.o.dock_armed);
    // 样机 支架微振。连续两帧方向差超过 0.05，但没有持续离架。
    tick(&r,(Vec){.616f,0,.787f},bias);
    tick(&r,(Vec){.57f,0,.822f},bias);
    tick(&r,dock,bias);
    assert(r.o.phase==PARKED);
    tick(&r,(Vec){.54f,0,.842f},bias);
    tick(&r,(Vec){.54f,0,.842f},bias);
    assert(r.o.phase==ARMED_LIFT);
    observe_center(&r.o,&r.pose);
    for(int i=0;i<lroundf(3/dt);i++)tick(&r,dock,bias);
    assert(r.o.phase!=PARKED);
    Personal u={0};
    personal_open(&u,&r.o);
    press(&r,&u,202);
    for(int i=0;i<lroundf(4/dt);i++){
        tick(&r,dock,bias);
        personal_update(&u,&r.o,&r.pose,dt);
    }
    assert(u.page==CHECK_STAND && press(&r,&u,400)==STORE_VIEW);
    personal_close(&u,&r.o,&r.pose,true);
    for(int i=0;i<lroundf(3/dt);i++)tick(&r,dock,bias);
    assert(r.o.phase==PARKED);
}
// ---- 从斜握换到另一倾角。原地转腕保留视差，抬手并减速才改临时正面。----
static void regrip(float dt){
    const float rad=.01745329252f;
    for(int dir=-1;dir<=1;dir+=2)for(int motion=0;motion<4;motion++){
        Run r={.dt=dt};
        float start=36*rad,delta=dir*24.f;
        r.o.profile=(ViewProfile){.version=1,.left=49.7f,.right=45.f,
            .neutral={0,cosf(start),-sinf(start)},.dock={.033f,.997f,-.073f}};
        Vec a={cosf(start),0,-sinf(start)};
        for(int i=0;i<lroundf(3/dt);i++)tick(&r,a,bias);
        int n=lroundf(.8f/dt);
        Vec w=bias;w.y-=delta/(n*dt);
        for(int i=1;i<=n;i++){
            float t=i/(float)n,theta=start+delta*rad*t;
            float push=motion && t<.21f?1:motion==1 && t>.73f && t<.95f?-1:0;
            if(motion==3 && i==n-2)push=-1;
            float g=1+dir*push*.033f;
            a=(Vec){cosf(theta),0,-sinf(theta)};
            tick(&r,(Vec){a.x*g,0,a.z*g},w);
        }
        for(int i=0;i<lroundf(4/dt);i++)tick(&r,a,bias);
        printf("grip %.0f Hz turn %.0f pattern %d pitch %.3f lifts %u\n",1/dt,delta,motion,r.o.angles.x,r.o.lifts);
        if(motion==1)assert(r.o.lifts==1 && fabsf(r.o.angles.x)<.35f);
        else assert(!r.o.lifts && fabsf(r.o.angles.x)>15);
        observe_center(&r.o,&r.pose);
        assert(!r.o.angles.x && r.o.profile.left==49.7f && r.o.profile.dock.z==-.073f);
    }
}
// ---- 离座后一路转动超过 2.2 秒。短暂缓速不应锁定。真正停住只锁一次。----
static void pickup_pause(float dt){
    Run r={.dt=dt};
    r.o.profile=(ViewProfile){.version=1,.dock={0,1,0}};
    yaw(&r,4,0,0);
    assert(r.o.phase==PARKED);
    yaw(&r,.16f,15,.12f);
    assert(r.o.phase==CARRY);
    yaw(&r,1.2f,28,0);
    yaw(&r,.08f,0,0);
    yaw(&r,1.4f,34,0);
    assert(r.o.phase==CARRY);
    Run moving=r;
    yaw(&moving,2.6f,50,0);
    assert(moving.o.phase!=CARRY);
    yaw(&r,.30f,0,0);
    assert(r.o.phase==WATCH && fabsf(r.o.angles.y)<.01f);
    yaw(&r,.6f,-13,0);
    yaw(&r,5,0,0);
    assert(r.o.lifts==1 && fabsf(r.o.angles.y+13)<.1f);
}
// ---- 传感器绕腕轴转动。加速与减速对称，切向和向心分量都来自转腕。----
static void pivot(Run *r,bool pitch,float angle,float start,float arm,float duration){
    const float rad=.01745329252f;
    int n=lroundf(duration/r->dt);
    duration=n*r->dt;
    for(int i=0;i<n;i++){
        float u=(i+.5f)/n,k=angle*rad;
        float w=k*30*u*u*(1-u)*(1-u)/duration;
        float alpha=k*60*u*(1-u)*(1-2*u)/(duration*duration);
        float theta=start+k*u*u*u*(10-15*u+6*u*u);
        float tangent=arm*alpha/9.80665f,normal=arm*w*w/9.80665f;
        Vec a=pitch?(Vec){cosf(theta)-tangent,0,-sinf(theta)-normal}:(Vec){1,-tangent,-normal};
        Vec gyro=bias;
        if(pitch)gyro.y-=w/rad;
        else gyro.x+=w/rad;
        tick(r,a,gyro);
    }
}
static void pivot_sweep(float dt){
    for(int axis=0;axis<2;axis++)for(int j=-6;j<=6;j++)for(int t=3;t<=10;t++){
        Run r={.dt=dt};
        float angle=axis?25:30,base=.30f,end=base+angle*.01745329252f;
        pivot(&r,axis,0,base,0,3);
        observe_center(&r.o,&r.pose);
        pivot(&r,axis,0,base,0,1);
        pivot(&r,axis,angle,base,j*.03f,t*.1f);
        pivot(&r,axis,0,end,0,2);
        assert(!r.o.lifts && !r.o.correction.returns);
        assert(axis?r.o.angles.x>15:r.o.angles.y>19);
        pivot(&r,axis,-angle,end,j*.03f,1);
        pivot(&r,axis,0,base,0,2);
        assert(r.o.correction.returns==1 && !r.o.lifts);
        assert(fabsf(r.o.angles.y)<.2f && fabsf(r.o.angles.x)<.2f);
    }
    printf("pivot %.0f Hz 208 paths OK\n",1/dt);
}
static ViewPoint hold_view(ViewCenter *c,float dt,float x,float y,float seconds){
    ViewPoint out={0};
    for(int i=0;i<lroundf(seconds/dt);i++)out=view_center_step(c,(ViewPoint){x,y},dt);
    return out;
}
static void return_center(float dt){
    ViewCenter c={0};
    ViewPoint zero={0};
    ViewPoint v=hold_view(&c,dt,1,1,3);
    assert(v.yaw==1 && v.pitch==1 && !c.returns);
    hold_view(&c,dt,-18,1,1);
    hold_view(&c,dt,-3,-3,2);
    assert(!c.returns);
    v=hold_view(&c,dt,1,1,.8f);
    assert(c.returns==1 && c.locked && !view_distance(c.center,zero));
    assert(!view_distance(v,zero));
    v=hold_view(&c,dt,20,1,5);
    assert(c.returns==1 && !c.locked && fabsf(v.yaw-20)<.01f);
    v=hold_view(&c,dt,1.2f,3,.8f);
    assert(c.returns==2 && c.locked && !view_distance(v,zero));
    assert(fabsf(c.center.yaw-.33f)<.01f && fabsf(c.center.pitch-.6f)<.01f);
    for(int i=0;i<50;i++){
        hold_view(&c,dt,1,18,.3f);
        v=hold_view(&c,dt,1.2f,3,.5f);
        assert(view_distance(c.center,zero)<=2.001f && c.returns==(unsigned)i+3);
    }
    assert(view_distance(c.center,zero)>1.99f);
    hold_view(&c,dt,1,18,.3f);
    hold_view(&c,dt,1.2f,4.7f,4);
    assert(!c.locked && c.returns==52);
    view_center_step(&c,zero,.12f);
    assert(!c.returns && !c.locked && !c.armed && !view_distance(c.center,zero));
    hold_view(&c,dt,18,1,.35f);
    hold_view(&c,dt,2.6f,0,3);
    assert(!c.locked && !view_distance(c.center,zero));
    hold_view(&c,dt,1,-12,.5f);
    hold_view(&c,dt,-2.6f,0,3);
    assert(!c.locked && !view_distance(c.center,zero));
    for(int i=0;i<2;i++){
        view_center_reset(&c);
        float speed=i?5:60;
        for(float x=-20;x<=20;x+=speed*dt)view_center_step(&c,(ViewPoint){x,.2f},dt);
        assert(!c.returns);
    }
    Run r={.dt=dt};
    yaw(&r,3,0,0);yaw(&r,.45f,18,0);yaw(&r,.45f,-17,0);yaw(&r,1,0,0);
    assert(r.o.correction.locked && fabsf(r.pose.x)<.0001f);
    observe_center(&r.o,&r.pose);
    assert(!r.o.correction.locked && !r.o.correction.returns);
    r.o.calibrating=true;
    yaw(&r,.45f,18,0);yaw(&r,.45f,-17,0);yaw(&r,1,0,0);
    assert(!r.o.correction.returns && r.o.angles.y>.95f);
}
// ---- 桌面短停后立刻转腕。两个方向都保留原始位移，不把侧面学成正面。----
static void quick_look(float dt){
    for(int sign=-1;sign<=1;sign+=2){
        Run r={.dt=dt};
        r.o.profile.dock=(Vec){0,1,0};
        yaw(&r,4,0,0);
        yaw(&r,.16f,15,.12f);
        yaw(&r,.37f,17,0);
        yaw(&r,.067f,0,0);
        assert(r.o.phase==CARRY);
        yaw(&r,.25f,sign*30,0);
        assert(r.o.phase==WATCH && r.o.recovery.enabled);
        yaw(&r,3,0,0);
        assert(r.o.angles.y*sign>19 && !r.o.recovery.confirmed);
        yaw(&r,.4f,-sign*30,0);
        yaw(&r,.8f,0,0);
        assert(fabsf(r.o.angles.y)<.2f);
        observe_center(&r.o,&r.pose);
        assert(!r.o.recovery.enabled);
    }
}
// ---- 只在双向扫过、回到两端中间并真正停住后修复。----
static void repair_test(float dt){
    for(int sign=-1;sign<=1;sign+=2)for(int vertical=0;vertical<=1;vertical++){
        ViewRecovery r={.enabled=true};
        ViewPoint zero={0},a={-14*sign,0},b={44*sign,0},mid={15*sign,0};
        if(vertical){a=(ViewPoint){0,-14*sign};b=(ViewPoint){0,44*sign};mid=(ViewPoint){0,15*sign};}
        view_recover(&r,a,dt);
        for(int i=0;i<2/dt;i++)view_recover(&r,a,dt);
        assert(!r.confirmed);
        view_recover(&r,b,dt);
        for(int i=0;i<.2f/dt;i++)view_recover(&r,mid,dt);
        assert(!r.confirmed);
        for(int i=0;i<1/dt;i++)view_recover(&r,b,dt);
        assert(!r.confirmed);
        ViewPoint prev=mid;
        for(int i=0;i<2/dt;i++){
            ViewPoint out=view_recover(&r,mid,dt);
            assert(view_distance(prev,out)<=36*dt+.01f);
            prev=out;
        }
        assert(r.confirmed && view_distance(prev,zero)<.02f);
        assert(view_distance(view_recover(&r,b,dt),zero)>28);
        view_recover(&r,b,.12f);
        assert(!r.enabled);
    }
}
// ---- 首秒变速横转。途中降到 30°/秒不应回缩。噪声、反向和主动俯仰独立验证。----
static void variable_sweep(Run initial,int sign){
    float dt=initial.dt;
    Run r=initial;
    float last=0;
    for(int i=0;i<lroundf(.22f/dt);i++){
        float speed=i%3?30:165;
        yaw(&r,dt,sign*speed*dt,0);
        float now=sign*r.o.angles.y;
        assert(now>last);
        last=now;
    }
    assert(r.o.phase==WATCH && r.o.pitch_follow>0 && last>13);
    Run steady=r;
    yaw(&steady,.25f,0,0);
    assert(!steady.o.pitch_follow && fabsf(steady.o.angles.y-r.o.angles.y)<.05f);
    Run manual=r;
    observe_center(&manual.o,&manual.pose);
    assert(!manual.o.pitch_follow && !manual.o.recovery.enabled);
    Run gap=r;
    gap.dt=.10f;tick(&gap,rest,bias);
    assert(!gap.o.pitch_follow);
    for(int dir=-1;dir<=1;dir+=2)for(int speed=6;speed<=60;speed*=10){
        Run tilt=r;
        Vec w=bias;w.y-=dir*speed;
        for(int i=0;i<lroundf(.22f/dt);i++)tick(&tilt,rest,w);
        assert(!tilt.o.pitch_follow && dir*tilt.o.angles.x>(speed==6?.65f:8));
    }
    Run reverse=initial;
    yaw(&reverse,dt,sign*150*dt,0);
    yaw(&reverse,.14f,-sign*30*.14f,0);
    assert(reverse.o.phase==CARRY && !reverse.o.pitch_follow);
}
// ---- 无短停，抬手接横扫。左右反向验证，单帧打滑不可成为原点。----
static void direct_sweep(float dt){
    Run r={.dt=dt};
    r.o.profile.dock=(Vec){0,1,0};
    yaw(&r,4,0,0);
    yaw(&r,.16f,15,.12f);
    yaw(&r,.30f,9,0);
    assert(r.o.phase==CARRY);
    for(int sign=-1;sign<=1;sign+=2){
        variable_sweep(r,sign);
        Run s=r;
        yaw(&s,.2f,sign*30,0);
        assert(s.o.phase==WATCH && s.o.recovery.enabled);
        yaw(&s,2,0,0);
        assert(s.o.angles.y*sign>18);
        Run spike=r;
        yaw(&spike,dt,sign*6,0);
        yaw(&spike,dt,-sign*6,0);
        assert(spike.o.phase==CARRY);
        yaw(&spike,.4f,0,0);
        assert(spike.o.phase==WATCH && fabsf(spike.o.angles.y)<.1f);
    }
}
// ---- 可选输入为 样机 的原始 CSV。重启分段，按键后重置。----
static void recorded_pickup(const char *path){
    FILE *f=fopen(path,"r");
    assert(f);
    char line[512];
    assert(fgets(line,sizeof line,f));
    Run r={0};
    int seg=0,key=0,checks=0,rows=0;
    double last=0;
    while(fgets(line,sizeof line,f)){
        double t;
        int section,button,ax,ay,az,gx,gy,gz;
        assert(sscanf(line,"%d,%lf,%*d,%d,%d,%d,%d,%d,%d,%d",&section,&t,&ax,&ay,&az,&gx,&gy,&gz,&button)==9);
        if(section!=seg){
            seg=section;key=button;last=-1;
            r=(Run){0};
            r.o.profile=(ViewProfile){.version=1,.left=49.7f,.right=45,.dock={.033f,.997f,-.073f}};
        }
        r.dt=last<0?1.f/30:(float)(t-last);
        last=t;
        tick(&r,(Vec){ax/8192.f,ay/8192.f,az/8192.f},(Vec){gx/64.f,gy/64.f,gz/64.f});
        if(key!=button){observe_center(&r.o,&r.pose);key=button;}
        float x=r.o.angles.y,y=r.o.angles.x;
        if(seg==1 && t>4.75 && t<4.77){assert(x<-19 && r.o.phase!=CARRY);checks|=1;}
        if(seg==1 && t>5.35 && t<5.36){assert(x>19 && r.o.phase!=CARRY);checks|=2;}
        if(seg==1 && t>12.50 && t<12.51){
            assert(!button && fabsf(x)<4 && fabsf(y)<2);checks|=4;
            printf("replay before button yaw=%.2f pitch=%.2f\n",x,y);
        }
        if(seg==2 && t>17.34 && t<17.42){assert(r.o.phase!=CARRY && x<-14);checks|=8;}
        // 第三段从 V18.1 首版启动后第 5.68 秒开始，按板端秒数标记。
        if(seg==3 && t>33.11 && t<33.14){assert(x<-18 && r.o.phase!=CARRY);checks|=16;}
        if(seg==3 && t>55.98 && t<56.01){
            assert(x>18 && r.o.phase!=CARRY);checks|=32;
            printf("replay direct right yaw=%.2f pitch=%.2f\n",x,y);
        }
        if(seg==3 && t>57.51 && t<57.54){assert(x<-17);checks|=64;}
        if(seg==3 && t>58.31 && t<58.34){assert(x>18);checks|=128;}
        // 第四段两次拿起。第二次右转有多次减速，画面不能逆向回缩。
        if(seg==4 && t>17.65 && t<17.70){assert(x<-17);checks|=256;}
        if(seg==4 && t>19.75 && t<19.78){assert(x>17);checks|=512;}
        if(seg==4 && t>26.31 && t<26.37){assert(r.o.phase==PARKED);checks|=1024;}
        if(seg==4 && t>28.49 && t<28.50){assert(x>16 && r.o.phase==WATCH);checks|=2048;}
        if(seg==4 && t>28.59 && t<28.61){assert(x>18);checks|=4096;}
        if(seg==4 && t>29.29 && t<29.31){
            assert(x>19 && fabsf(y)<2 && r.o.phase==WATCH);checks|=8192;
            printf("replay variable right yaw=%.2f pitch=%.2f\n",x,y);
        }
        if(seg==4 && t>29.96 && t<29.98){assert(x<-18 && fabsf(y)<3);checks|=16384;}
        if(seg==4 && t>35.30 && t<35.35){assert(r.o.phase==PARKED);checks|=32768;}
        rows++;
    }
    fclose(f);
    assert(seg>=2 && seg<=4);
    assert(checks==(seg==4?65535:seg==3?255:15) && r.o.phase==PARKED && rows>=6857);
    printf("replay real pickup replay %d samples OK\n",rows);
}
int main(int argc,char **argv){
    if(argc==2)recorded_pickup(argv[1]);
    replay(1.f/30);replay(.02f);replay(1.f/60);
    for(int i=0;i<3;i++){
        float dt=1.f/(i==0?30:i==1?50:60);
        direct_sweep(dt);quick_look(dt);repair_test(dt);pivot_sweep(dt);return_center(dt);
        calibration(dt);landing(dt);return_trip(dt);stand_return(dt);regrip(dt);pickup_pause(dt);
    }
    puts("V18.2 pivot + return center + first pause + observer + profile + placement + short hold + gentle docking OK");
    return 0;
}
