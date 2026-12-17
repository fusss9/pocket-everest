/**
 * [INPUT]: lead.h 的观察角序列与上屏时间
 * [OUTPUT]: 线性外推的观察角。角速度一阶低通，低速时平滑抑制噪声，单帧推量有上限
 * [POS]: V17 降低转动到画面的延迟。约 27 ms 绘制加等刷新与推屏，画面落后姿态约 40 至 50 ms
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "lead.h"
#include <math.h>

#define TAU_V 0.045f    // 角速度平滑时间常数。太短放大噪声，太长停手时冲过头
#define TAU_GAIN 0.15f  // 启用和停用的渐变时间，避免切换时画面跳一下
#define SOFT_SPEED 0.12f // 每秒满量程的 12% 处使用一半增益，静止时不放大细小噪声
#define GAIN 0.85f      // 只推 85%，停手时少冲一点
#define JUMP 0.25f      // 单帧观察角变化超过这个值当作换原点，丢掉历史
#define MAX_STEP 0.12f  // 单帧最多往前推这么多（观察角满量程为 1）

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

void lead_track(Lead *l, float x, float y, float dt, bool active, bool cut)
{
    if (!l->primed || cut || dt <= 0 || dt > 0.2f || fabsf(x - l->x) > JUMP || fabsf(y - l->y) > JUMP) {
        l->vx = l->vy = 0;
        l->gain = 0;
    } else {
        const float a = dt / (dt + TAU_V);
        l->vx += ((x - l->x) / dt - l->vx) * a;
        l->vy += ((y - l->y) / dt - l->vy) * a;
    }
    if (dt > 0 && dt <= .2f && !cut)
        l->gain += ((active ? 1.f : 0.f) - l->gain) * fminf(1, dt / TAU_GAIN);
    l->x = x;
    l->y = y;
    l->primed = true;
}

void lead_apply(const Lead *l, float lead_s, float *x, float *y)
{
    const float speed2 = l->vx * l->vx + l->vy * l->vy;
    const float k = GAIN * l->gain * lead_s * speed2 / (speed2 + SOFT_SPEED * SOFT_SPEED);
    *x = clampf(*x + clampf(l->vx * k, -MAX_STEP, MAX_STEP), -1, 1);
    *y = clampf(*y + clampf(l->vy * k, -MAX_STEP, MAX_STEP), -1, 1);
}

float lead_seconds(int measured_us)
{
    // 双刷新节拍下实测应在 35 至 60 ms。没测到或超出 20 至 90 ms 时用 45 ms。
    return measured_us >= 20000 && measured_us <= 90000 ? measured_us * 1e-6f : 0.045f;
}
