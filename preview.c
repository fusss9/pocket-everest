/**
 * [INPUT]: 七份板端资源与主机版网格、昼夜及风场函数。
 * [OUTPUT]: 生成 300 帧 460 × 460 的 RGB565 小端像素。
 * [POS]: 只控制观察角与采样时刻。日出、日落附近放慢展示。
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "day.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static uint8_t fog[VIEW*VIEW];
static uint16_t geometry[10000],ridge[928*320],sample[928*928];
static uint16_t actual[VIEW*VIEW];
static Model mountain;
static Camera camera;

static size_t load(const char *name,void *data,size_t capacity){
    FILE *f=fopen(name,"rb");
    assert(f);
    size_t n=fread(data,1,capacity,f);
    assert(fgetc(f)==EOF);
    fclose(f);
    return n;
}
static void draw(uint16_t *out){
    for(int y=0;y<VIEW;y+=BAND_H)
        mesh_render(&mountain,&camera,out+VIEW*y,y,y+BAND_H<VIEW?y+BAND_H:VIEW);
}
int main(void){
    const uint16_t *layers[]={sample,ridge};
    size_t n=load("main/day_mesh.bin",geometry,sizeof geometry);
    assert(mesh_load(&mountain,geometry,n,layers));
    assert(load("main/day_fog.bin",fog,sizeof fog)==sizeof fog);
    assert(load("build/check14/ridge.raw",ridge,sizeof ridge)==sizeof ridge);
    mountain.layer[LAND].width=mountain.layer[LAND].height=928;
    summit_init(ridge,fog);
    day_init(sample,fog);
    mesh_fog(&mountain,fog);
    day_season(1,1);
    day_select(0,1);
    // 同一时刻多算一轮晨光。重合区只混合两轮云场，跨日不跳帧。
    enum { frames=300, overlap=25 };
    static uint16_t head[overlap][VIEW*VIEW];
    FILE *out=fopen("build/check14/day.raw","wb");
    if(!out)return 1;
    for(int i=0;i<frames+overlap;i++){
        double t=(double)i/frames, phase=t*6.283185307179586;
        double elapsed=30*(t-.68*sin(2*phase)/12.566370614359172);
        mesh_day(1+(int64_t)(elapsed*1000000));
        mesh_project(&mountain,&camera,.30f*sin(phase),-.12f*cos(phase),0);
        draw(actual);
        if(i<overlap)memcpy(head[i],actual,sizeof actual);
        if(i>=frames){
            int j=i-frames;
            float x=j/(overlap-1.f),w=x*x*(3-2*x);
            for(int k=0;k<VIEW*VIEW;k++){
                int a=actual[k],b=head[j][k];
                int r=roundf((1-w)*(a>>11)+w*(b>>11));
                int g=roundf((1-w)*((a>>5)&63)+w*((b>>5)&63));
                int blue=roundf((1-w)*(a&31)+w*(b&31));
                actual[k]=(r<<11)|(g<<5)|blue;
            }
        }
        if(fseek(out,(long)(i%frames)*sizeof actual,SEEK_SET))return 1;
        if(fwrite(actual,1,sizeof actual,out)!=sizeof actual)return 1;
    }
    return fclose(out)!=0;
}
