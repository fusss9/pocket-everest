/**
 * [INPUT]: 公开版主循环与 summit_net.h。
 * [OUTPUT]: 提供空的同步入口，保留设备本地控制。
 * [POS]: 不发送六轴数据。天气与校时在 summit_net.c 中执行。
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "summit_net.h"
#ifdef EVEREST_PUBLIC
// 公开固件不接受桌面指令，也不向网络发送传感器数据。
void net_imu_start(void){}
void net_observer(const Observer *o,bool ready){}
bool net_center(unsigned center){return false;}
void net_day(int64_t now){}
bool net_request(uint16_t *revision,bool *close){return false;}
bool net_zoom(uint16_t revision,bool close){return false;}
void net_imu(int64_t time,const int16_t raw[6],unsigned center,const Cal *cal,
             const Zoom *zoom,uint16_t revision,const Weather *wx,bool fresh){}
#endif
