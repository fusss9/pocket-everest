/**
 * [INPUT]: 鱼鹰光电 HiFi 播放器（ESP32-S31） 硬件接线。
 * [OUTPUT]: 定义屏幕尺寸、控制引脚和六轴地址。
 * [POS]: 仅适用于本项目的 HiFi 板型。
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#pragma once
#include "sdkconfig.h"

#define PANEL 460
#define X_GAP 10

#define BOARD_HIFI_S31 1
#define PIN_LCD_CS 37
#define PIN_LCD_PCLK 38
#define PIN_LCD_D0 39
#define PIN_LCD_D1 40
#define PIN_LCD_D2 42
#define PIN_LCD_D3 43
#define PIN_LCD_RST 36
#define PIN_LCD_VCI_EN 44   /* 高 = 屏供电 */
#define PIN_TP_SDA 48       /* I2C0：触摸 CST820、IMU QMI8658、AXP2101、RTC 共用这一条总线 */
#define PIN_TP_SCL 47
#define PIN_TP_RST 46
#define PIN_TP_INT 45
#define PIN_KEY 61          /* 屏下方的键，低电平按下 */
#define IMU_ADDR 0x6B
