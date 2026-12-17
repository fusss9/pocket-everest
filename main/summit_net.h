/**
 * [INPUT]: 首次配网行、板载 NVS 与六轴、峰顶状态
 * [OUTPUT]: 后台联网、校时与天气。桌面控制由 imu_wifi.c 提供空接口
 * [POS]: 连接任务和主循环之间只交换定长消息
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#pragma once
#include "summit.h"
#ifdef EVEREST_DAY
void net_day(int64_t now);
void net_observer(const Observer *o,bool ready);
bool net_center(unsigned center);
#endif
void net_start(void);
void net_imu_start(void);
void net_imu(int64_t time,const int16_t raw[6],unsigned center,const Cal *cal,
             const Zoom *zoom,uint16_t revision,const Weather *wx,bool fresh);
bool net_request(uint16_t *revision,bool *close);
bool net_zoom(uint16_t revision,bool close);
void net_configure(const char *line);
bool net_sample(Weather *w,int64_t now);
bool net_configured(void);
