# main/
> L2 | Parent: [工程地图](../AGENTS.md)

- CMakeLists.txt 固定公开模式并嵌入日照资源。
- idf_component.yml 声明驱动和 JSON 组件依赖。
- board.h 定义鱼鹰光电 HiFi 播放器的 屏幕、按键、总线和 IMU 接线。
- main.c 读取触控和六轴，调度校准、时钟及渲染。
- everest.h 定义模块共享的观测和场景状态。
- clock.c、clock.h 转换板端时钟与显示时间。
- display.c 初始化面板并提交帧。
- imu_wifi.c 提供空同步接口，禁用桌面通信。
- summit_net.c、summit_net.h 负责串口配网、授时与天气。
- pose.c 识别握持、放置与横转。
- motion.c 处理运动与姿态输入。
- view_center.h 计算双轴回程校正。
- lead.c、lead.h 根据显示延时预测视角。
- personal.c、personal.h 维护个人档案和支架状态。
- personal_draw.c 绘制校准页面。
- level.c 绘制方向标定与水平仪。
- hud.c 绘制峰顶信息，labels.h 存储中文与数字字条。
- summit.c、summit.h 提供峰顶模式状态。
- views.c 解码近脊并调度双核绘制。
- mesh.c、mesh.h 投影网格，绘制山体、内壁与玻璃。
- cloud.h 保留云层接口类型，实际风场由 day.c 驱动。
- day.c、day.h 计算四季曝光、天光和云场。
- summit_wind.c 合成旗云与风吹雪。
- noise.h 提供量化噪声阈值。
- day_mesh.bin 存储网格，day_fog.bin 提供雾蒙版。
- day_banks.bin 提供双层云场，day_light.bin 提供曝光。
- day_wind.bin、day_plume.bin 提供风场和旗云。
- day_ledge.jpg 提供近脊纹理。

[PROTOCOL]: Update this header on change, then check AGENTS.md
