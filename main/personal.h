/**
 * [INPUT]: everest.h 的六轴姿态、观察原点与独立个人档案
 * [OUTPUT]: 触屏入口、五步自动采样与纠偏提示、支架录入、对比预览、存档请求和图层
 * [POS]: 校准只编辑草稿。主循环负责 NVS 提交及原轴向标定
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#pragma once
#include "everest.h"

typedef enum {
    CLOSED, MENU, FRONT, SIDE_A, BACK_A, SIDE_B, BACK_B, PREVIEW,
    STAND, CHECK_STAND, RESET_VIEW
} Page;
typedef enum { STAY, AXES, STORE_VIEW } Edit;
typedef enum { HOLD_STILL, TURN_MORE, TURN_OTHER, TURN_LESS, RETURN_FRONT, TILT_LESS } FitHint;
typedef struct {
    Page page;
    FitHint hint;
    ViewProfile draft,original;
    Quat sample[5],anchor;
    Vec up[3],start;
    float elapsed,stable,jitter,noise,delay;
    Vec dock_sum;
    bool compare,blocked,contact,moved;
    int x,y;
} Personal;

float personal_dwell(Page page);
bool profile_valid(const ViewProfile *v);
void personal_open(Personal *u,Observer *o);
void personal_close(Personal *u,Observer *o,Pose *p,bool commit);
Edit personal_touch(Personal *u,Observer *o,Pose *p,bool down,int x,int y);
void personal_update(Personal *u,Observer *o,Pose *p,float dt);
void personal_draw(uint16_t *fb,const Personal *u);
