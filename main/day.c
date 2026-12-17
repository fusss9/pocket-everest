/**
 * [INPUT]: banks.cjs 周期云场，mesh.c 的逐行遮挡、clock.c 的 UTC 时间和四季曝光
 * [OUTPUT]: 双向选时选季、定光年循环、快拍、连续风时、太阳时、分相天光查表、山体与内壁同步的 PSRAM 曝光缓存、年度预混色表、分层视差、空段跳过和透射率合成
 * [POS]: 每帧先确定时间和材质，再向两个绘制核发布只读状态
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
#include "day.h"
#include "clock.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include <string.h>
#include <time.h>
#include <math.h>

enum { WIDTH=1024, HEIGHT=224, COLOR_BYTES=4096*3, TABLE_BYTES=16*COLOR_BYTES };
extern const uint8_t banks[] asm("_binary_day_banks_bin_start");
extern const uint8_t bank_end[] asm("_binary_day_banks_bin_end");
extern const uint8_t samples[] asm("_binary_day_light_bin_start");
extern const uint8_t samples_end[] asm("_binary_day_light_bin_end");
uint16_t day_color[4096];
static const uint8_t *lights=samples;
enum { PHASES=64 };
static uint16_t (*annual)[4096];
static const int seconds[]={30,90,300,0,12,32};
static int mode=1,pick,season;
static int64_t flow_us,season_notice;
static float year_pos;
static float gain=1.6f,summer,autumn,winter;
static const float rates[]={3.9f,1.6f,.55f,.32f,5.2f,1.18f};
static uint8_t transmission[32];
static int64_t last,hold_end;
static uint16_t revision;
static float hour=6.12f;
static uint16_t *vapor;
static uint32_t palette[2048];
static int16_t first_row[2],last_row[2];
static float wind[2],lift[2],drift;
typedef struct {int x,dx,lo,hi;float y,step;} Strip;
static Strip layer[2];
DayFrame daylight_frame;

static inline float clamp(float t){return fmaxf(0,fminf(1,t));}
static float smooth(float x){x=clamp(x);return x*x*(3-2*x);}
static float lerp(float a,float b,float f){return a+(b-a)*f;}
static uint16_t rgb(float r,float g,float b,float f){
    return ((int)(31*clamp(r)+1-f)<<11)|((int)(63*clamp(g)+f)<<5)|(int)(31*clamp(b)+1-f);
}
static inline unsigned spread(unsigned c){return (c|(c<<16))&0x07e0f81fu;}
static inline uint16_t blend(unsigned a,unsigned b,unsigned w){
    unsigned c=((spread(a)*(32-w)+spread(b)*w+0x02008010u)>>5)&0x07e0f81fu;
    return c|(c>>16);
}
// 每次变光只更新色样。像素查表不再同时读取两张大图。
static void expose(int from,int to,int w){
    const uint8_t *a=lights+from*COLOR_BYTES,*b=lights+to*COLOR_BYTES;
    for(int i=0;i<4096;i++,a+=3,b+=3){
        int r=a[0]*(256-w)+b[0]*w;
        int g=a[1]*(256-w)+b[1]*w;
        int blue=a[2]*(256-w)+b[2]*w;
        day_color[i]=(((r*31+32768)>>16)<<11)|(((g*63+32768)>>16)<<5)|((blue*31+32768)>>16);
    }
}
void day_init(uint16_t *index,const uint8_t *opacity){
    size_t n=4*WIDTH*HEIGHT;
    if(bank_end-banks!=n || samples_end-samples<TABLE_BYTES)abort();
    vapor=heap_caps_malloc(n,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(!vapor)abort();
    memcpy(vapor,banks,n);
    for(int k=0;k<2;k++){
        first_row[k]=HEIGHT;
        for(int y=0;y<HEIGHT;y++)for(int x=0;x<WIDTH;x++){
            if(vapor[(k*HEIGHT+y)*WIDTH+x]){
                if(y<first_row[k])first_row[k]=y;
                last_row[k]=y;
                break;
            }
        }
    }
    // 云场只占低 11 位。空白纹素就地记录本行连续空段的长度。
    for(int y=0;y<2*HEIGHT;y++){
        uint16_t *row=vapor+y*WIDTH;
        int gap=0;
        for(int i=WIDTH-1;i>=0;i--){
            if(row[i])gap=0;
            else row[i]=0x8000|(++gap);
        }
    }
    const uint16_t *src=(const uint16_t *)(samples+TABLE_BYTES);
    memset(index,0,928*928*2);
    for(int y=0;y<460;y++)for(int x=0;x<460;x++){
        if(opacity[460*y+x]>=32)continue;
        if((const uint8_t *)(src+4)>samples_end || (src[0]|src[1]|src[2]|src[3])>=4096)abort();
        uint16_t *p=index+2*(y*928+x);
        p[0]=src[0];p[1]=src[1];p[928]=src[2];p[929]=src[3];src+=4;
    }
    if((const uint8_t *)src!=samples_end)abort();
    // 变光帧要读两组 12 KiB 的曝光。只在启动时从闪存搬运一次。
    uint8_t *cache=heap_caps_malloc(TABLE_BYTES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(cache)lights=memcpy(cache,samples,TABLE_BYTES);
    // 定光年循环只用晨光。按四季预混，腾出换季帧的计算时间。
    annual=heap_caps_malloc(4*PHASES*sizeof *annual,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
    if(annual)for(int i=0;i<4*PHASES;i++){
        int a=i/PHASES;
        expose(a*4,((a+1)%4)*4,(i%PHASES)*256/PHASES);
        memcpy(annual[i],day_color,sizeof day_color);
    }
    const Surface s={.rgb=index,.fog=opacity,.width=928};
    for(int i=15;i>=0;i--){
        expose(i,i,0);
        mesh_bake_light(&s,i);
    }
    mesh_mix_light(0,0,0);
}
void day_season(int next,int64_t now){
    if((unsigned)next>4)return;
    if(next){
        season=next-1;
        if(mode==5)mode=1;
    }
    pick=next;
    revision++;
    season_notice=now+1450000;
    ESP_LOGI("day","pick=%d season=%d",pick,season);
}
void day_select(int next,int64_t now){
    if((unsigned)next>=6)return;
    revision++;hold_end=season_notice=0;
    mode=next;
    if(next==4)hour=4.f;
    if(next==5){hour=6.35f;year_pos=0;pick=season=0;}
    last=now;
    ESP_LOGI("day","mode=%d seconds=%d",mode,seconds[mode]);
}
void day_swipe(int dx,int64_t now){day_select(mode>=4?1:(mode+(dx<0?1:3))%4,now);}
// 竖滑每像素四分钟。拖动期间只固定光照，不停止风。
void day_drag(int dy,int64_t now){
    if(mode==3||mode==5)mode=1;
    season_notice=0;
    flow_us-=(int64_t)dy*240000;
    hour=fmodf(hour+48-dy/15.f,24);
    hold_end=now+1500000;
    revision++;
}
void day_remote(int rev,int next,int minutes,int64_t now){
    if(rev!=revision || (unsigned)next>=6 || minutes < -6 || minutes>=1440)return;
    if(minutes<=-2){day_season(-2-minutes,now);return;}
    if(minutes<0)day_select(next,now);
    else if(next!=3&&next!=5){
        mode=next;
        float target=minutes/60.f;
        flow_us+=(int64_t)((target-hour)*3600000.f);
        hour=target;
        day_drag(0,now);
    }
}
void day_preview(int minutes,int64_t now){
    if((unsigned)minutes>=1440)return;
    hour=minutes/60.f;
    mode=1;last=now;season_notice=hold_end=0;revision++;
}
// 珠峰经度、均时差与太阳赤纬给出近似昼长。无日历时继续循环。
static float solar(time_t utc){
    struct tm t;
    gmtime_r(&utc,&t);
    float b=6.2831853f*(t.tm_yday+1-81)/365;
    float time=(t.tm_hour+86.925f/15)+(t.tm_min+t.tm_sec/60.f+9.87f*sinf(2*b)-7.53f*cosf(b)-1.5f*sinf(b))/60;
    if(time>=24)time-=24;
    float half=12/3.14159265f*acosf(-tanf(.4885f)*tanf(.409f*sinf(b)));
    float d=fabsf(time-12);
    float pos=d<=half?6*d/half:6+6*(d-half)/(12-half);
    return time<12?12-pos:12+pos;
}
static void skylight(uint16_t (*sky)[16],int count,float light,float gold,float dusk){
    static int previous_sky=-1;
    // 金色晨光和全夜时段的天空与季节无关。云层仍独立变密。
    int key=(int)(128*light)*512+(int)(128*gold)*2+(dusk>0);
    if(light*(1-gold)>.0001f||key!=previous_sky){
        previous_sky=key;
        static const uint8_t order[16]={0,11,6,13,3,8,5,14,12,7,10,1,15,4,9,2};
        for(int i=0;i<count;i++){
            float y=(i*.5f-56)/460.f;
            float h=expf(-4.5f*fabsf(y-.48f));
            float band=smooth((y-.21f)/.34f)*(.48f+.45f*dusk);
            float r=lerp(.006f+.07f*h,lerp(.012f+.378f*h,lerp(.012f+.049f*h,.88f,band),gold),light);
            float g=lerp(.012f+.114f*h,lerp(.09f+.64f*h,lerp(.023f+.265f*h,.5f-.18f*dusk,band),gold),light);
            float b=lerp(.044f+.206f*h,lerp(.272f+.728f*h,lerp(.091f+.699f*h,.40f-.15f*dusk,band),gold),light);
            float mist=light*h*(1-gold);
            r=clamp(r+mist*(.19f*summer-.07f*autumn+.11f*winter));
            g=clamp(g+mist*(.09f*summer-.10f*autumn+.055f*winter));
            b=clamp(b-mist*(.04f*summer+.07f*autumn));
            unsigned red=496*r+.5f,green=1008*g+.5f,blue=496*b+.5f;
            for(int j=0;j<16;j++){
                int n=order[j];
                sky[i][j]=(((red+15-n)>>4)<<11)|(((green+n)>>4)<<5)|((blue+15-n)>>4);
            }
        }
    }
    float density=1+.53f*summer-.54f*autumn-.68f*winter;
    for(int a=0;a<32;a++)transmission[a]=32-(int)fminf(31,a*density+.5f);
    for(int j=0;j<64;j++){
        float l=j/63.f;
        float r=lerp(.029f+.215f*l,lerp(.265f+.67f*l,.188f+.812f*l,gold),light);
        float g=lerp(.052f+.303f*l,lerp(.425f+.54f*l,.24f+(.59f-.30f*dusk)*l,gold),light);
        float b=lerp(.13f+.432f*l,lerp(.69f+.31f*l,.424f+(.34f-.37f*dusk)*l,gold),light);
        unsigned tone=spread(rgb(r,g,b,.5f));
        for(unsigned a=0;a<32;a++)palette[j*32+a]=tone*(32-transmission[a])+0x02008010u;
    }
}
void day_update(int64_t now,uint16_t (*sky)[16],int length){
    float dt=last?(now-last)*1e-6f:0;
    last=now;
    time_t utc=time(NULL);
    bool wait=mode==3 && utc<1767225600;
    gain+=clamp(dt*5)*(rates[wait?1:mode]-gain);
    flow_us+=(int64_t)(dt*gain*1e6f);
    if(mode==5){
        year_pos=fmodf(year_pos+dt/8,4);
        season=(int)year_pos;
    }else if(mode==3&&!wait){
        hour=solar(utc);
        if(!pick){
            struct tm date;
            time_t local=utc+20700;
            gmtime_r(&local,&date);
            season=((date.tm_mon+10)%12)/3;
        }
    }else if(now>=hold_end){
        hour+=dt*24/(wait?90:seconds[mode]);
        if(!pick)season=(season+(int)(hour/24))%4;
        hour=fmodf(hour,24);
    }
    // 时间轴只在自然跨日时推进季节。夜间共用月光曝光渐变。
    int a=season;
    float mix=0;
    if(mode==5)mix=smooth((year_pos-a-.33f)/.67f);
    else if(!pick && (mode!=3 || wait)){
        if(hour>=21)mix=smooth((hour-21)/6);
        if(hour<3){a=(a+3)%4;mix=smooth((hour+3)/6);}
    }
    int b=(a+1)%4;
    summer=(a==1?1-mix:0)+(b==1?mix:0);
    autumn=(a==2?1-mix:0)+(b==2?mix:0);
    winter=(a==3?1-mix:0)+(b==3?mix:0);
    DayFrame *f=&daylight_frame;
    f->flow_ms=(int32_t)(flow_us/1000);
    f->pick=pick;f->season=season;
    f->phase=(int)((a+mix)*10000+.5f)%40000;
    f->revision=revision;
    f->mode=mode;
    f->flags=(now<hold_end?1:0)|(wait?2:0);
    f->show_season=now<season_notice && mode!=4;
    f->hour=hour;
    float x=fabsf(hour-12);
    float light=1-smooth((x-5.6f)/1.64f);
    float gold=smooth((x-3.1f)/2.55f)*(1-smooth((x-6.13f)/.95f));
    int warm=hour<12?0:2;
    // 相同纹素坐标，仅混合照度，不切换几何。
    float weight=x<=5.65f?gold:1-smooth((x-6.12f)/1.12f);
    int w=(int)(256*weight+.5f);
    int state=(mode==5?1<<23:0)+w*4+(x<=5.65f?0:2)+(warm==2);
    int year=a*257+(int)(mix*256+.5f);
    state+=year*2048;
    static int previous=-1;
    if(state!=previous){
        // 主峰与漫反射使用同一对曝光、同一份权重。年循环按预混相位取整。
        int from=4*a+(x<=5.65f?1:3),to=4*a+warm;
        if(mode==5 || mix>0){
            int slot=mode==5?0:3;
            from=4*a+slot;
            to=4*b+slot;
            w=year%257;
        }
        if(mode==5&&annual){
            int phase=(int)((a+mix)*PHASES+.5f)%(PHASES*4);
            memcpy(day_color,annual[phase],sizeof day_color);
            from=4*(phase/PHASES);
            to=(from+4)%16;
            w=(phase%PHASES)*256/PHASES;
        }else expose(from,to,w);
        mesh_mix_light(from,to,w);
        previous=state;
    }
    f->night=(int)(32*(1-light)+.5f);
    static int prev=-1;
    int key=(year/8)*131072+(int)(128*light)*512+(int)(128*gold)*2+(hour>12);
    if(key!=prev){skylight(sky,length,light,gold,hour>12);prev=key;}
    for(int k=0;k<2;k++){
        int speed=k?25:14;
        int64_t cycle=WIDTH*1000000LL;
        wind[k]=((flow_us%cycle+cycle)*speed%cycle)*1e-6f;
        lift[k]=24*summer-34*autumn-46*winter+10*sinf(wind[k]*(6.2831853f*3/WIDTH))+6*sinf(wind[k]*(6.2831853f*7/WIDTH));
    }
    uint16_t ice=rgb(.18f+light*(.72f+.10f*gold),.26f+light*(.70f-.13f*gold),
                     .45f+light*(.55f-.29f*gold),.5f);
    summit_wind(f->flow_ms*.001f,summer,autumn,winter,light,ice,((year+2)/4)*33+f->night);
    drift=(now%256000000LL)*1e-6f;
}
// 两层云沿不同深度的投影视线前进。边缘止于各自的内壁交点。
void day_view(int k,float step,float x,float y){
    Strip *s=&layer[k];
    float edge=k?8:13;
    s->step=step;
    s->x=(int)((x+wind[k])*65536);
    s->dx=(int)(step*65536);
    s->y=y-(k?161:56)+lift[k];
    s->lo=fmaxf(0,ceilf((edge-x)/step));
    s->hi=fminf(VIEW,floorf((460-edge-x)/step));
}
static inline uint16_t over(uint16_t bg,unsigned c){
    unsigned q=((spread(bg)*transmission[c&31]+palette[c])>>5)&0x07e0f81fu;
    return q|(q>>16);
}
void IRAM_ATTR day_bank(int k,uint16_t *dst,int first,int end){
    Strip s=layer[k];
    if(s.lo>=s.hi)return;
    for(int y=first;y<end;y++){
        int v=(int)(s.y+y*s.step);
        if(v<first_row[k]||v>last_row[k])continue;
        const uint16_t *row=vapor+(k*HEIGHT+v)*WIDTH;
        uint16_t *p=dst+(y-first)*VIEW;
        int u=s.x+s.lo*s.dx+(int)(2.4f*65536*sinf(.044f*v+.06135923f*wind[k]));
        // 只在边缘计算墙面衰减。中心用预乘色，保留六位云光。
        int l=s.lo+16,r=s.hi-16;
        if(l>r)l=r=(s.lo+s.hi)/2;
        for(int x=s.lo;x<l;x++,u+=s.dx){
            unsigned c=row[(u>>16)&1023];
            if(c<2048)p[x]=over(p[x],(c&~31u)|(((c&31)*(x-s.lo))>>4));
        }
        // 只画轮廓两侧。保留原始定点坐标，跨过山体后风相位连续。
        Hidden cut=hidden[k][y];
        int x=l;
        for(int part=0;part<2;part++){
            int stop=part||cut.lo>=r?r:cut.lo;
            if(part&&cut.hi>x){
                int to=cut.hi<r?cut.hi:r;
                u+=(to-x)*s.dx;
                x=to;
            }
            while(x<stop){
                unsigned c=row[(u>>16)&1023];
                if(c>=32768){
                    // 扣除首纹素的小数部分。只跨过严格透明的区间。
                    int remain=((int)(c&32767)<<16)-(u&65535);
                    int jump=(remain+s.dx-1)/s.dx;
                    if(jump>stop-x)jump=stop-x;
                    x+=jump;
                    u+=jump*s.dx;
                }else{
                    p[x]=over(p[x],c);
                    x++;
                    u+=s.dx;
                }
            }
        }
        for(;x<s.hi;x++,u+=s.dx){
            unsigned c=row[(u>>16)&1023];
            if(c<2048)p[x]=over(p[x],(c&~31u)|(((c&31)*(s.hi-1-x))>>4));
        }
    }
}
void day_stars(uint16_t *line,const Camera *cam,int y,int lo,int hi){
    if(!daylight_frame.night)return;
    float v=cam->sky_y+y*cam->sky_step;
    int i=(int)(v*.5f);
    unsigned seed=i*2654435769u;
    float u=fmodf((seed>>16)/128.f+512-2*drift,512);
    int x=(int)((u-cam->sky_x)/cam->sky_step);
    if(x>=lo&&x<hi&&v<238){
        float a=clamp(1-fabsf(v-2*i-.97f))*(.11f+.43f*((seed>>7)&31)/31.f);
        line[x]=blend(line[x],0xbebf,(int)(daylight_frame.night*a));
    }
}
