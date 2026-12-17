/**
 * [INPUT]: 思源黑体 CN Medium 字体文件、四季、校准提示和峰顶 HUD
 * [OUTPUT]: 个人校准步骤、纠偏与支架确认字条、原校准和 HUD 的 4 位透明度字条、海拔数字和单位
 * [POS]: 离线准备板端 UI，运行时不需要字体引擎
 * [PROTOCOL]: Update this header on change, then check AGENTS.md
 */
const {chromium}=require('playwright-core'),fs=require('fs')
const items={
 fit_wait:['放稳后请点保存',16],fit_store:['保存支架角度',19],fit_menu:['视角设置',23],fit_user:['个人视角',21],fit_dock:['记录支架',21],fit_axes:['方向标定',21],fit_reset:['恢复默认视角',19],
 fit_front:['自然正看',23],fit_left:['向左转动盒子',23],fit_right:['向另一侧转动',23],fit_back:['回到正面',23],
 fit_still:['拿稳后自动记录',16],fit_wider:['再转一点，停一下',16],fit_again:['再往正面转一点',16],
 fit_other:['方向相反，请换一侧',16],fit_less:['转得太多，往回一点',16],fit_level:['把屏幕稍微扶正',16],
 fit_preview:['左右转动，试试手感',19],fit_demo:['切换到默认视角',18],fit_mine:['切换到个人视角',18],
 fit_place:['放到常用支架上',21],fit_placed:['角度已采样，请点保存',19],
 fit_yes:['确认恢复',21],fit_clear:['清除个人视角和支架记录？',19],fit_keep:['保存个人视角',19],
 fit_cancel:['长按按键取消',16],
 yearAuto:['自动四季',18],spring:['春 · 晴雪',18],summer:['夏 · 云海',18],autumn:['秋 · 澄空',18],winter:['冬 · 霜雪',18],
 peakName:['珠穆朗玛峰',25],metre:['m',31],
 temperature:['气温  °C',16],pressure:['气压  hPa',16],wind:['风速  m/s',16],
 estimate:['峰顶估算',15],cached:['估算缓存',15],waiting:['等待天气同步',16],
 source:['Open-Meteo',13],tz:['北京时间',15],noTime:['等待校时',15],
 title:['倾斜校准',26],flat:['屏幕朝上平放',30],right:['压低左边',30],down:['压低下边',30],
 check:['检查方向',30],level:['摆好后短按',21],confirm:['短按确认',21],back:['长按取消',17],
 checkHint:['光点应朝低处移动',18],save:['短按保存',21],ok:['已回正',21],done:['已保存',21],
 lost:['传感器未就绪',24],failed:['未能保存',21],stabilize:['请静置一秒',21],
 hint:['压到约 25° 再短按',18],still:['平放好再短按',18],reconnect:['请检查设备并重启',18]
}
const digits='0123456789-.:/,'
for(let i=0;i<digits.length;i++)for(const size of [15,28,31])items['digit'+size+'_'+i]=[digits[i],size]
;(async()=>{
 const b=await chromium.launch({channel:'chrome'})
 try{
 const page=await b.newPage()
 const font=fs.readFileSync(process.argv[2]).toString('base64')
 await page.evaluate(async data=>{
   const face=new FontFace('EverestLabels','url(data:font/otf;base64,'+data+')',{weight:'500'})
   document.fonts.add(await face.load())
 },font)
 const out=['/* [INPUT]: labels.cjs 的中文提示。',' * [OUTPUT]: 透明度字条。',' * [POS]: 校准页与峰顶 HUD 文字。',' * [PROTOCOL]: Update this header on change, then check AGENTS.md',' */','#pragma once','typedef struct { int w,h;const unsigned char *data; } Label;']
 for(const [name,[value,size]] of Object.entries(items)){
   const {w,h,data}=await page.evaluate(([value,size])=>{
     const c=document.createElement('canvas'),ctx=c.getContext('2d')
     ctx.font='500 '+size+'px "EverestLabels", sans-serif'
     const w=c.width=Math.ceil(ctx.measureText(value).width/2)*2+8,h=c.height=size+12
     ctx.font='500 '+size+'px "EverestLabels", sans-serif'
     ctx.textBaseline='middle';ctx.fillText(value,4,h/2+1)
     const pixels=ctx.getImageData(0,0,w,h).data,data=[]
     for(let i=3;i<pixels.length;i+=8)data.push((pixels[i]&240)|(pixels[i+4]>>4))
     return {w,h,data}
   },[value,size])
   // 校准浮层使用四级字形。裁掉上下留白，为应用分区保留空间。
   if(name.startsWith('fit_')){
     const n=Math.floor((h-size-2)/2)*w/2,trim=data.slice(n,data.length-n),bits=[]
     for(let i=0;i<trim.length;i+=2){
       const a=trim[i],b=trim[i+1]
       bits.push((a&192)|((a&12)<<2)|((b&192)>>4)|((b&12)>>2))
     }
     out.push('static const Label txt_'+name+'={'+w+','+(size+2)+',(const unsigned char[]){'+bits.join(',')+'}};')
     continue
   }
   out.push('static const Label txt_'+name+'={'+w+','+h+',(const unsigned char[]){'+data.join(',')+'}};')
 }
 for(const size of [15,28,31])out.push('static const Label *const digits'+size+'[]={'+[...digits].map((_,i)=>'&txt_digit'+size+'_'+i).join(',')+'};')
 fs.writeFileSync('main/labels.h',out.join('\n')+'\n')
 }finally{await b.close()}
})()
