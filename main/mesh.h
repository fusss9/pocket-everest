/**
 * [INPUT]: mesh.cjs 生成的小端三角网格和两张曲面材质、云透射率、风场增量表与玻璃尺寸
 * [OUTPUT]: 可变视距的原生地形与内壁投影、观察窗、盖板高光、反射采样、子像素预滤波、三角形分带索引与分行渲染接口
 * [POS]: 板端与主机使用相同的三角形投影和内壁算法
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#pragma once
#include "everest.h"
#include "cloud.h"
#include <stddef.h>
enum { VIEW=SCREEN, ROW=VIEW, BANDS=(SCREEN+BAND_H-1)/BAND_H };
enum { LAND, LEDGE, SURFACES, MAX_POINTS=640, MAX_LAND_FACES=1024 };
typedef struct {uint16_t x,y,z;} Point3;
typedef struct {uint16_t a,b,c;} Face;
typedef struct {
    const Point3 *p;
    const Face *faces;
    const uint16_t *rgb;
    const uint8_t *fog;
    int count,n,width,height;
} Surface;
typedef struct {Surface layer[SURFACES];bool translucent[MAX_LAND_FACES],windy[MAX_LAND_FACES];} Model;
typedef struct {float x,y;} Projected;
typedef struct {
    Wind wind;
    int size;
    uint8_t glint[4][VIEW],spark[4][33];
    float key_x,key_y;
    float left,right,top,bottom;
    int side[VIEW],cap[VIEW];
    int rx[VIEW],ry[VIEW],mirror_x[VIEW],mirror_y[VIEW];
    float sky_x,sky_y,sky_step;
    int sky_shift[(VIEW+7)/8];
    Projected screen[MAX_POINTS];
    uint32_t visible[BANDS][(MAX_LAND_FACES+31)/32];
} Camera;
bool mesh_load(Model *m,const void *data,size_t len,const uint16_t *rgb[SURFACES]);
void mesh_prefilter(const Surface *src,uint16_t *dst);
void mesh_fog(Model *m,const uint8_t *fog);
void mesh_project_at(const Model *m,Camera *cam,float x,float y,float zoom,float distance);
void mesh_project(const Model *m,Camera *cam,float x,float y,float zoom);
void mesh_rim(const Camera *cam,uint16_t *dst,int first,int end);
void mesh_room(const Camera *cam,uint16_t *dst,int first,int end);
void mesh_surface(const Model *m,const Camera *cam,uint16_t *dst,int first,int end);
void mesh_render(const Model *m,const Camera *cam,uint16_t *dst,int first,int end);
