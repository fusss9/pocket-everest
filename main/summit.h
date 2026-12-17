/**
 * [INPUT]: 触摸点、北京时间、联网气象样本
 * [OUTPUT]: 双击状态、缩放与海拔进度、气象缓存、运动帧回读、整帧和分带提示叠加接口
 * [POS]: 主循环与无硬件依赖的峰顶交互共享
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#pragma once
#include "everest.h"
#include "clock.h"
typedef struct {
    int64_t began,released,lockout;
    int x,y,last_x,last_y;
    bool down,drag;
} Tap;
typedef struct {
    bool close;
    float progress,rise;
    unsigned frames;
    int64_t started,last;
    int worst_us;
} Zoom;
typedef struct {int date,hm,temp,pressure,wind;} Weather;
bool double_tap(Tap *tap,bool down,int x,int y,int64_t now);
float zoom_tick(Zoom *z,float dt);
bool weather_parse(const char *line,Weather *out);
int altitude_cm(const Zoom *zoom);
void hud_draw(uint16_t *dst,const Weather *wx,bool fresh,int opacity,ClockTime time,int height_cm);
typedef struct {
    Weather weather;
    ClockTime time;
    int opacity,height_cm;
    bool fresh;
} Hud;
void hud_band(uint16_t *dst,int first,int end,int stride,const Hud *hud);
#ifdef ESP_PLATFORM
int views_draw(uint16_t *dst,float x,float y,float zoom,const Hud *hud,bool motion_shot,LevelNote note);
#endif
