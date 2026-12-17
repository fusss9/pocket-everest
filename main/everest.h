/**
 * [INPUT]: view_center.h 的双轴回程状态、物理按键、六轴采样和目标视角
 * [OUTPUT]: 后台页写入、整帧交接和 32 行分带布局、分带提示、校准状态、个人视角、离座短停、分轴跟随、变速转腕证据与双向回程修复、支架重入与放置状态、观察角与渲染接口
 * [POS]: 显示、姿态与场景间共享的契约
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "view_center.h"
enum { SCREEN=460, BAND_H=32, STRIDE=464, FRAME_SIZE=STRIDE*STRIDE*2 };
typedef struct { float x,y,z; } Vec;
typedef struct {
    uint32_t version;
    float bx,by,rx,ry,dx,dy,roll,pitch;
} Cal;
typedef enum { SCENE, FLAT, RIGHT, DOWN, CHECK, UNAVAILABLE } Stage;
typedef struct {
    Cal active, draft;
    Vec smooth,anchor,vel;   /* vel 供临界阻尼弹簧用 */
    float steady,x,y,roll,pitch;
    bool valid,ready;
    Stage stage;
} Motion;
typedef struct {float x,y,z,w;} Quat;
typedef struct {
    Quat q,origin;
    Vec mean,bias,gravity,trend;
    int axis,count;
    float still,x,y;
    bool ready;
} Pose;
// ---- 珠峰独占观察原点。其他场景继续使用 Pose 的手动原点。----
typedef struct {
    uint32_t version;
    float left,right,jitter;
    Vec neutral,dock; // 机身坐标系下的单位重力方向。零向量表示未录入支架。
} ViewProfile;
typedef enum { WATCH, ARMED_LIFT, CARRY, LANDING, PARKED } GripPhase;
typedef struct {
    GripPhase phase;
    ViewCenter correction;
    ViewRecovery recovery;
    float turn_time,turn_arc;
    float pitch_follow,pitch_arc; // 横扫后剩余的抬手跟随秒数与主动俯仰角程
    bool brief,turn_pitch;
    ViewProfile profile;
    Vec impulse,angles,baseline,up,prev,support;
    float quiet,window,effort,arc,age,settle,rest_g,previous_g;
    float speed,stable,impact,moved,return_time,drift,away,depart;
    // 离开已记住的倾角后重新待命。单纯左右扫视不重新吸附。
    float dock_hold,dock_away;
    bool pickup,dock_armed,displaced,calibrating,manual,rotating;
    // 换握仅保留一次加速与减速的短时证据。个人档案不保存临时原点。
    Vec grip_start,previous_rate;
    float rotation_g;
    float grip_age,grip_g,push,brake;
    unsigned lifts;
} Observer;
Vec view_relative(Quat reference,Quat attitude);
void observe_update(Observer *o,Pose *p,const Cal *cal,Vec accel,Vec gyro,float dt);
void observe_center(Observer *o,Pose *p);
void pose_update(Pose *p,const Cal *cal,Vec accel,Vec gyro,float dt);
void pose_center(Pose *p);
bool cal_valid(const Cal *c);
void motion_update(Motion *m,Vec v,float dt);
bool motion_key(Motion *m,bool held);
typedef enum { NOTE_NONE, NOTE_STILL, NOTE_OK, NOTE_SAVED, NOTE_ERROR } LevelNote;
void level_note_band(uint16_t *dst,int first,int end,int stride,LevelNote note);
void level_wait(uint16_t *frame);
void level_draw(uint16_t *dst,const Motion *m,bool saved,bool error);
void display_init(void);
uint16_t *display_begin(void);
int display_present(void);
void display_stamp(int64_t sampled_us);   // 这一页用的姿态在何时采样（V17 外推用）
int display_lead_us(void);                // 采样到上屏的平滑实测值，未测到为 0

int display_submit(const uint16_t *frame);
#ifndef ESP_PLATFORM
// V6 对照测试专用。
typedef struct {
    const uint16_t *rgb;
    const uint8_t *depth;
    float du,dv;
} Layer;
void warp_draw(uint16_t *dst,const Layer *src);
void warp_zoom(uint16_t *dst,const Layer *src,float zoom);
#endif
void views_init(void);
uint16_t *frame_alloc(void);

