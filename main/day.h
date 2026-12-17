/**
 * [INPUT]: 四季各四组无云曝光、双层云场、板载时钟、滑动与桌面选时、偏轴投影
 * [OUTPUT]: 山体与内壁共用的曝光档位、每帧只读光照、季节、风时、逐行遮挡区间、旗云、吹雪、近脊色表与定光年循环档位
 * [POS]: 绘制前更新，双核只读同一帧
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#pragma once
#include "mesh.h"
typedef struct {
    int night,show_season;
    float hour;
    uint16_t revision;
    uint8_t mode,flags;
    int32_t flow_ms;
    uint16_t phase;
    uint8_t pick,season;
} DayFrame;
extern DayFrame daylight_frame;
// 不透明山体覆盖的半开区间。下标指被遮挡的远云或近雾。
typedef struct {int16_t lo,hi;} Hidden;
extern Hidden hidden[SURFACES][VIEW];
extern uint16_t ridge_color[4096];
void summit_init(uint16_t *tile,const uint8_t *mask);
void summit_wind(float t,float summer,float autumn,float winter,float light,uint16_t tint,int key);
void summit_project(float step,float x,float y);
void summit_draw(int layer,uint16_t *dst,int first,int end);
void mesh_bake_light(const Surface *s,int key);
void mesh_mix_light(int a,int b,int weight);
void mesh_day(int64_t now);
extern uint16_t day_color[4096];
void day_init(uint16_t *index,const uint8_t *opacity);
void day_update(int64_t now,uint16_t (*sky)[16],int length);
void day_view(int k,float step,float x,float y);
void day_bank(int k,uint16_t *dst,int first,int end);
void day_stars(uint16_t *line,const Camera *cam,int y,int lo,int hi);
void day_season(int pick,int64_t now);
void day_select(int mode,int64_t now);
void day_swipe(int dx,int64_t now);
void day_drag(int dy,int64_t now);
void day_remote(int revision,int next,int minutes,int64_t now);
void day_preview(int minutes,int64_t now);
