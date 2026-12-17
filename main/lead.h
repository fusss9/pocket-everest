/**
 * [INPUT]: everest.h 的握持阶段、每帧的观察角（pose.x / pose.y）、帧间隔、是否允许外推、实测的采样到上屏时间
 * [OUTPUT]: 往前推算到画面真正亮起那一刻的观察角
 * [POS]: V17 姿态外推。正常观看与静止后再转腕时启用，双向修复、回程锁定、搬动、放置、回正、演示与回读都不推
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#pragma once
#include "everest.h"

// 静止后等候拿起期间仍可转腕。离座或出现搬动脉冲时暂缓预测。
static inline bool lead_watching(const Observer *o)
{
    if(o->recovery.confirmed && view_distance(o->recovery.aim,o->recovery.offset)>.01f)return false;
    return !o->correction.locked && !o->calibrating && (o->phase == WATCH ||
        (o->phase == ARMED_LIFT && o->depart <= 0 && o->window == 0));
}

typedef struct {
    float x, y, vx, vy, gain;
    bool primed;
} Lead;

// 记下这一帧的观察角，更新平滑后的角速度。cut 为真时丢掉历史（回正、换原点）。
void lead_track(Lead *l, float x, float y, float dt, bool active, bool cut);
// 按 lead_s 秒往前推，结果限制在观察角范围 [-1, 1] 内。
void lead_apply(const Lead *l, float lead_s, float *x, float *y);
// 实测时间没就绪或离谱时用的默认值，单位秒。
float lead_seconds(int measured_us);
