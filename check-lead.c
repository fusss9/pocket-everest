/**
 * [INPUT]: main/lead.c，合成的观察角轨迹（慢摆、快转急停、静置噪声、换原点），30 Hz 采样、45 ms 上屏延迟
 * [OUTPUT]: 外推后上屏时刻的误差比不推小、急停冲过头有上限、静置抖动受限、再转腕立即跟随、换原点不甩、双向修复、回程锁定与停用时不推
 * [POS]: V17 姿态外推的主机测试，test.sh 调用
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "main/lead.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define DT (1.f / 30)
#define LAG 0.045f

typedef float (*Path)(float t);
static float sway(float t) { return .6f * sinf(2 * 3.14159265f * .5f * t); }
// 0.4 秒内从 0 转到 0.7 后急停（速度不连续，最难的情况）
static float flick(float t) { return t < 1 ? 0 : t < 1.4f ? .7f * (t - 1) / .4f : .7f; }

static unsigned seed = 1;
static float noise(float a) { seed = seed * 1103515245u + 12345u; return a * (((seed >> 8) & 0xffff) / 32767.5f - 1); }

// 回放 seconds 秒，返回上屏时刻误差的均方根；worst 是急停后（t>1.4）冲过终点的最大量
static float run(Path f, float seconds, bool predict, float jitter, float *worst, float *spread)
{
    Lead l = {0};
    double se = 0, s1 = 0, s2 = 0;
    int n = 0;
    *worst = 0;
    for (float t = 0; t < seconds; t += DT) {
        const float seen = f(t) + noise(jitter);
        float x = seen, y = 0;
        lead_track(&l, seen, 0, DT, true, false);
        if (predict) lead_apply(&l, LAG, &x, &y);
        if (t < .5f) continue;                              // 给平滑和渐变留出起步时间
        const float e = x - f(t + LAG);
        se += e * e;
        s1 += x; s2 += x * x;
        n++;
        if (f == flick && t > 1.4f && x - .7f > *worst) *worst = x - .7f;
    }
    *spread = sqrtf(fmaxf(0, (float)(s2 / n - (s1 / n) * (s1 / n))));
    return sqrtf((float)(se / n));
}

int main(void)
{
    float w, sp, w0, sp0;
    const float slow0 = run(sway, 6, false, 0, &w0, &sp0), slow1 = run(sway, 6, true, 0, &w, &sp);
    printf("sway rms %.4f -> %.4f\n", slow0, slow1);
    assert(slow1 < slow0 * .35f);                           // 慢摆：误差至少减到三分之一

    const float fast0 = run(flick, 3, false, 0, &w0, &sp0), fast1 = run(flick, 3, true, 0, &w, &sp);
    printf("flick rms %.4f -> %.4f overshoot %.4f\n", fast0, fast1, w);
    assert(fast1 < fast0 * .8f);
    assert(w < .06f);                                       // 急停冲过头不到满量程的 6%（约 1.5°）

    seed = 7;
    run(flick, .9f, false, .004f, &w0, &sp0);
    seed = 7;
    run(flick, .9f, true, .004f, &w, &sp);
    printf("still spread %.4f -> %.4f\n", sp0, sp);
    assert(sp < sp0 * 1.15f);

    // 停留后首次转腕，尚未达到切回 WATCH 的 12°。
    Observer o = {.phase=ARMED_LIFT};
    Lead wrist = {0};
    for (int i=0; i<30; ++i) lead_track(&wrist,0,0,DT,lead_watching(&o),false);
    float u=.02f, v=-.015f;
    lead_track(&wrist,u,v,DT,lead_watching(&o),false);
    lead_apply(&wrist,LAG,&u,&v);
    assert(u>.025f && v<-.018f);
    o.recovery=(ViewRecovery){.confirmed=true,.aim={12,0}};
    assert(!lead_watching(&o));
    o.recovery.offset=o.recovery.aim;
    assert(lead_watching(&o));
    o.correction.locked=true;
    assert(!lead_watching(&o));
    o.correction.locked=false;
    o.window=DT;
    assert(!lead_watching(&o));
    o.window=0; o.depart=1;
    assert(!lead_watching(&o));
    for (int phase=CARRY; phase<=PARKED; ++phase) {
        o=(Observer){.phase=phase};
        assert(!lead_watching(&o));
    }
    lead_track(&wrist,.03f,.02f,DT,false,true);
    assert(wrist.vx==0 && wrist.vy==0 && wrist.gain==0);
    puts("V17 wrist restart + carry/landing/park cut OK");

    // 换原点：观察角一帧内从 0.5 跳到 0，推出来的值不能甩出去
    Lead l = {0};
    for (int i = 0; i < 30; i++) lead_track(&l, .5f, 0, DT, true, false);
    lead_track(&l, 0, 0, DT, true, true);
    float x = 0, y = 0;
    lead_apply(&l, LAG, &x, &y);
    assert(fabsf(x) < 1e-6f);
    // 停用：渐变到零后不再推
    for (int i = 0; i < 30; i++) lead_track(&l, i * .02f, 0, DT, false, false);
    x = .58f; y = 0;
    lead_apply(&l, LAG, &x, &y);
    assert(fabsf(x - .58f) < .002f);
    // 范围：推出去也不超过 ±1
    l = (Lead){0};
    for (int i = 0; i < 30; i++) lead_track(&l, .9f + i * .01f, 0, DT, true, false);
    x = 1; y = 0;
    lead_apply(&l, LAG, &x, &y);
    assert(x <= 1);
    assert(fabsf(lead_seconds(0) - .045f) < 1e-6f && fabsf(lead_seconds(52000) - .052f) < 1e-6f && lead_seconds(200000) == .045f);
    puts("V17 lead OK");
    return 0;
}
