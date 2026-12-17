/**
 * [INPUT]: SNTP 或串口毫秒时间戳与板端单调微秒
 * [OUTPUT]: 上海时区日历、秒内进度及 PCF85063 校时入口
 * [POS]: 独立于天气模型和场景帧率
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#pragma once
#include <stdint.h>
#include <stdbool.h>
typedef struct {int date,hms,ms;} ClockTime;
bool clock_sync(const char *line,int64_t now);
ClockTime clock_read(int64_t now);
#ifdef ESP_PLATFORM
#include "driver/i2c_master.h"
void clock_init(i2c_master_bus_handle_t bus,int64_t now);
#endif
