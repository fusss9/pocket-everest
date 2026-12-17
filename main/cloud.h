/**
 * [INPUT]: cloud.cjs 烘焙的颜色与透射率差值、两倍采样的山体材质
 * [OUTPUT]: 云层缓存大小、启动解码和每帧颜色增量表。采样只修改材质颜色和雾透射率
 * [POS]: 与 mesh.c 共用纹理坐标，两个核共用帧首锁定的风场时刻
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
enum {
    CLOUD_FRAMES=32, CLOUD_PERIOD_US=12000000,
    CLOUD_TOP=108, CLOUD_SPLIT=300, CLOUD_END=408, CLOUD_RIGHT=448,
    CLOUD_START=288, MIST_START=96,
    CLOUD_WIDTH=CLOUD_RIGHT-CLOUD_START, MIST_WIDTH=CLOUD_RIGHT-MIST_START,
    CLOUD_BANK=CLOUD_WIDTH*(CLOUD_SPLIT-CLOUD_TOP),
    CLOUD_PIXELS=CLOUD_BANK+MIST_WIDTH*(CLOUD_END-CLOUD_SPLIT),
    CLOUD_BYTES=CLOUD_FRAMES*CLOUD_PIXELS,
    CLOUD_CODES=1024
};
typedef struct {
    uint32_t frame[CLOUD_FRAMES][CLOUD_PIXELS];
    int8_t slope[CLOUD_FRAMES][CLOUD_CODES][4];
    int count[CLOUD_FRAMES];
    uint32_t step[CLOUD_CODES][16];
} CloudCache;
typedef struct {const uint32_t *frame; const uint32_t (*step)[16];} Wind;
bool cloud_decode(CloudCache *cache,const int8_t *data,size_t bytes,const uint16_t *rock,const uint8_t *fog);
Wind cloud_at(CloudCache *cache,uint64_t us);
