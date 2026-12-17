<h1 align="center">珠穆朗玛峰 · Pocket Everest</h1>

<p align="center"><strong>简体中文</strong> · <a href="README.en.md">English</a></p>

<p align="center">
  <strong>把珠峰的一天，装进一块 2 英寸的屏幕。</strong><br>
  轻转手腕，近处的雪脊让开，远处的主峰露出来。手停了，云还在飘。<br>
  <strong>鱼鹰光电 HiFi 播放器（ESP32-S31）</strong> · 六轴视差 · 昼夜四季 · 离线运行
</p>

<p align="center">
  <a href="https://goofa.xyz/"><strong>搞点好玩的 · 口袋宇宙系列 ↗ goofa.xyz</strong></a><br>
  <a href="https://goofa.xyz/flash?work=everest&amp;board=hifi">网页烧录</a> · <a href="#操作指南">操作指南</a> · <a href="https://goofa.xyz/blog/everest-gyro">视角设计手记</a> · <a href="#从源码构建">从源码构建</a>
</p>

<p align="center"><a href="LICENSE"><img src="./docs/badges.svg" alt="V18.2 · ESP32-S31 · ESP-IDF 6.1.0 · Non-commercial"></a></p>

<p align="center"><img src="./docs/everest-preview.gif" width="256" height="256" alt="Everest from sunrise to starlight"></p>

<p align="center"><sub>12 秒看完珠峰的一天 · 板端渲染器离线生成 · <a href="docs/everest-day.mp4">原尺寸视频 460 × 460</a> · <a href="docs/everest-day.gif">大图 GIF</a></sub></p>

<h3 align="center">三步上手</h3>

| 1 · 准备设备 | 2 · 网页烧录 | 3 · 拿起看山 |
| :---: | :---: | :---: |
| 用 USB 数据线将鱼鹰光电 HiFi 播放器接到电脑 | 用桌面 Chrome 或 Edge 打开[烧录页](https://goofa.xyz/flash?work=everest&board=hifi)，核对珠峰 V18.2 并连接 USB | 启动后静置一秒，拿起轻转手腕，再双击屏幕看峰顶 |

> 烧录会替换当前应用。想保留原系统，请在写入前选择备份。若提示分区不兼容，请先核对[硬件与分区](#从源码构建)，不要强刷。

## 操作指南

| 动作 | 看看哪里变了 |
| --- | --- |
| 拿起来，左右轻转，再停在一侧 | 近处的雪脊和远处的山峰错开，云从山腰穿过去 |
| 双击屏幕 | 推近峰顶，海拔升到 8,848.86 米。再双击回到全景 |
| 左滑或右滑 | 在 90 秒、5 分钟、实时和 30 秒之间切换。数字档表示一天播多久 |
| 上滑或下滑 | 上滑调晚，下滑调早。实时模式下调时会进入循环 |
| 长按屏幕约 0.7 秒 | 在春、夏、秋、冬和自动之间轮换，留意雪线附近的岩面与峰顶旗云 |
| 正对自己，短按屏幕下方实体键 | 把当前握姿设为正面 |
| 长按实体键约 1 秒再松开 | 进入视角设置，按提示记录个人视角或常用支架 |

还没有设备？在 [goofa.xyz](https://goofa.xyz/) 的「口袋宇宙」里选择「珠穆朗玛峰」即可试玩。上表对应实机 V18.2。

## 山为什么看起来在玻璃后面

把屏幕看作一扇窗。窗框不动，观察点一变，近脊后面原本被挡住的部分就会露出来。

板端读取六轴数据，估计这一次握持的正面，再用偏轴透视重新投影山体网格。不同深度的云层按各自的速度移动。山体曝光、留雪和旗云的部分计算在制作资源时完成，设备每帧只处理当前画面需要的部分。

```mermaid
flowchart LR
  A[六轴采样] --> B[握持与回正]
  B --> C[观察点]
  C --> D[网格投影与遮挡]
  E[时刻与季节] --> F[积雪、光照与云场]
  F --> D
  D --> G[玻璃与峰顶信息]
  G --> H[460 × 460 屏幕]
```

一个边界很容易验证。把它放在桌上，只移动脑袋，画面不会跟着变。六轴能感知设备的运动，无法直接测出眼睛的位置。为什么拿起时的第一下右转最容易被自动回正吃掉，我在[这篇开发记录](https://goofa.xyz/blog/everest-gyro)里放了同一段动作的对照数据。

## 可选联网

离线可以看山、调时、换季和使用六轴。联网用于校时和获取天气估算。公开版关闭电脑端六轴同步。请勿用天气数据做登山决策。

关闭占用串口的监视器，在装有 pyserial 的 Python 环境里运行以下命令。第一条列出 USB 序列号，将第二条的两个参数换成设备序列号和 Wi-Fi 名称。

```sh
python3 -m serial.tools.list_ports -v
python3 provision.py USB_SERIAL "Wi-Fi 名称"
```

按提示输入密码。设备会在本地保存网络配置，请勿上传配网后的整机备份。

峰顶天气取自 [Open-Meteo](https://open-meteo.com/) 的模型估算，数据按 [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) 标注。它不能反映山顶的瞬时微气候。画面里的云、雪和日照属于场景模拟，手动拨动时间不会把天气切换成历史观测。

## 从源码构建

目标硬件为**鱼鹰光电 HiFi 播放器（ESP32-S31）**，16 MiB Flash、八线 PSRAM、460 × 460 CO5300 屏幕、CST820 触摸与 QMI8658 六轴。其他 S31 设备请先核对引脚、供电时序、屏幕驱动和分区。ESP32-S3 与 ESP32-P4 不能直接使用这个镜像。

使用 ESP-IDF 6.1.0 和对应的 RISC-V 工具链。在已激活 ESP-IDF 环境的终端执行以下命令，首次构建需要联网获取组件。

```sh
git clone https://github.com/fusss9/pocket-everest.git
cd pocket-everest
idf.py build
```

工程已指定 esp32s31。主应用输出为 `build/everest.bin`，它只包含应用分区。七份场景资源已嵌入应用，构建时无需安装 Blender。

如果你已核对硬件、备份原系统，并确定要使用仓库的引导程序和分区表，可运行以下命令。将 PORT 换成设备的实际串口名。

```sh
idf.py -p PORT flash monitor
```

这条命令会写入引导程序、分区表和应用。已有自定义分区的设备请先检查 `partitions.hifi.csv`，不要把应用文件当作整机镜像写到地址零。编译后留意容量提示，当前应用分区为 4 MiB。

## 想改一处，从哪里开始

| 我想改 | 先看 |
| --- | --- |
| 拿起、侧看、放回支架 | [pose.c](main/pose.c)、[view_center.h](main/view_center.h) |
| 转腕跟手程度 | [lead.c](main/lead.c)、[personal.c](main/personal.c) |
| 山体透视、遮挡和内壁 | [mesh.c](main/mesh.c) |
| 昼夜、四季与风吹雪 | [day.c](main/day.c)、[summit_wind.c](main/summit_wind.c) |
| 峰顶信息与天气 | [hud.c](main/hud.c)、[summit_net.c](main/summit_net.c) |
| 屏幕时序和引脚 | [display.c](main/display.c)、[board.h](main/board.h) |

改完回正逻辑，试试连续拿起两次。第二次边抬手边右转，停两秒，再回到正面。左右互换再做一遍。提问题时请附固件版本、设备型号、动作顺序和一小段能看到手腕的录像，记得遮住个人信息。

## 开发与再现

在 macOS 上用 Clang 运行视角测试。安装带 libx264 的 FFmpeg 后，还可以重新生成 README 动图和视频。

```sh
bash test.sh
bash preview.sh
```

主机预览调用与固件相同的山体、风场和昼夜函数，使用 FFmpeg 解码近脊纹理。脚本采样 300 帧并在跨日处混合相同时刻的云场。固件运行时无需播放这些媒体。这里提供的是已经烘焙好的场景输入，未包含 Blender 工程、原始高程和桌面同步服务。

只有修改界面文案时才需要重建字形。安装 Node.js、playwright-core 和 Google Chrome 后，运行 `node labels.cjs "/path/to/SourceHanSansCN-Medium.otf"`，字体文件由你自行提供。修改后检查中文排版与应用分区余量。

## 数据来源

地形基于 [Mapzen Terrain Tiles](https://registry.opendata.aws/terrain-tiles/) 的珠峰区域，经过网格化和美术处理。[地形署名说明](https://github.com/tilezen/joerd/blob/master/docs/attribution.md)

Global GMTED2010 and SRTM terrain data courtesy of the U.S. Geological Survey.

使用天气接口前请查看 [Open-Meteo 服务条款](https://open-meteo.com/en/terms)。商业用途需要另外确认服务授权。

## 非商业使用与合作

欢迎个人 DIY、学习、修改和免费分享。请保留署名，修改版请注明变更。预装销售、付费代刷和其他商业使用须先取得书面许可。详见[非商业源码许可协议](LICENSE)及[第三方声明](THIRD_PARTY.md)。这是源码可见的项目，采用自定义非商业许可。

想展示你做的版本，或聊聊商业合作，欢迎到[搞点好玩的](https://goofa.xyz/)留言。
