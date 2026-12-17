[搞点好玩的](https://goofa.xyz/) / **口袋宇宙系列**

# 珠穆朗玛峰 · Pocket Everest

一座住在 2 英寸屏幕里的山。转动手腕，越过近处的雪脊看主峰。停住，山也停住，云继续飘。

<p align="center">
  <a href="docs/everest-day.mp4"><img src="docs/everest-day.gif" width="320" alt="珠峰的一天，从清晨金色峰顶到白昼云海、日落和星夜，再回到日出"></a>
</p>

<p align="center">12 秒看完珠峰的一天 · <a href="docs/everest-day.mp4">查看 460 × 460 原尺寸视频</a></p>

**ESP32-S31 · V18.2 · [非商业源码许可](LICENSE)**

[在浏览器里试试](https://goofa.xyz/) · [用 USB 安装珠峰](https://goofa.xyz/flash?work=everest&board=hifi) · [我往右看，珠峰为什么非要回正？](https://goofa.xyz/blog/everest-gyro)

「口袋宇宙」是我在「搞点好玩的」里做的一组掌上微缩景观。这个仓库只收录珠峰。上面的动图用板端渲染代码在电脑上逐帧生成，压缩了一天的时间，在日出和日落附近稍作停留。它展示的是渲染结果，帧率不代表硬件实测。

我做这个小盒子，最初只想试一件事。能不能让人拿起来的第一反应，是歪一下手腕，看看山背后还有什么？

为了让这件事成立，玻璃边缘得留在原位，山体得有深度，手停下来时视角还得停得住。这个项目把它们放在一块 ESP32-S31 上。日照、四季和云层在设备上运行，断开电脑也能玩。

## 第一次拿起来

用的是 **FAKE POD NANO PRO S31**？用 USB 数据线连接电脑，在支持 Web Serial 的桌面 Chrome 或 Edge 打开[网页烧录](https://goofa.xyz/flash?work=everest&board=hifi)，核对设备和作品。需要保留原系统时先备份。遇到硬件或分区不兼容提示，先停下来核对，别强刷。

上电后静置一秒。从日照金山开始，试试这几个动作。

| 动作 | 看看哪里变了 |
| --- | --- |
| 拿起来，左右轻转，再停在一侧 | 近处的雪脊和远处的山峰错开，云从山腰穿过去 |
| 双击屏幕 | 推近峰顶，海拔升到 8,848.86 米。再双击回到全景 |
| 左滑或右滑 | 在 90 秒、5 分钟、实时和 30 秒之间切换。数字档表示一天播多久 |
| 上滑或下滑 | 上滑调晚，下滑调早。实时模式下调时会进入循环 |
| 长按屏幕约 0.7 秒 | 在春、夏、秋、冬和自动之间轮换，留意雪线附近的岩面与峰顶旗云 |
| 正对自己，短按屏幕下方实体键 | 把当前握姿设为正面 |
| 长按实体键约 1 秒再松开 | 进入视角设置，按提示记录个人视角或常用支架 |

手机网页提供交互预览。下面的硬件说明和操作以 HiFi 板端 V18.2 为准。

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

## 从源码构建

目标硬件为 HiFi 播放器 ESP32-S31，16 MiB Flash、八线 PSRAM、460 × 460 CO5300 屏幕、CST820 触摸与 QMI8658 六轴。其他 S31 设备请先核对引脚、供电时序、屏幕驱动和分区。ESP32-S3 与 ESP32-P4 不能直接使用这个镜像。

使用 ESP-IDF 6.1.0 和对应的 RISC-V 工具链。在已激活 ESP-IDF 环境的终端进入仓库根目录，首次构建需要联网获取组件。

```sh
idf.py build
```

工程已指定 esp32s31。主应用输出为 `build/everest.bin`，它只包含应用分区。七份场景资源已嵌入应用，构建时无需安装 Blender。

如果你已核对硬件、备份原系统，并确定要使用仓库的引导程序和分区表，可运行以下命令。将 PORT 换成设备的实际串口名。

```sh
idf.py -p PORT flash monitor
```

这条命令会写入引导程序、分区表和应用。已有自定义分区的设备请先检查 `partitions.hifi.csv`，不要把应用文件当作整机镜像写到地址零。编译后留意容量提示，当前应用分区为 4 MiB。

## 可选联网

离线可以看山、调时、换季和使用六轴。联网用于校时和获取天气估算。公开版关闭电脑端六轴同步。天气是模型估算，不能作为登山决策依据。

关闭占用串口的监视器，在装有 pyserial 的 Python 环境里运行以下命令。第一条列出 USB 序列号，将第二条的两个参数换成设备序列号和 Wi-Fi 名称。

```sh
python3 -m serial.tools.list_ports -v
python3 provision.py USB_SERIAL "Wi-Fi 名称"
```

按提示输入密码。设备会在本地保存网络配置，请勿上传配网后的整机备份。

峰顶天气取自 [Open-Meteo](https://open-meteo.com/) 的模型估算，数据按 [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) 标注。它不能反映山顶的瞬时微气候。画面里的云、雪和日照属于场景模拟，手动拨动时间不会把天气切换成历史观测。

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

## 数据来源

地形基于 [Mapzen Terrain Tiles](https://registry.opendata.aws/terrain-tiles/) 的珠峰区域，经过网格化和美术处理。[地形署名说明](https://github.com/tilezen/joerd/blob/master/docs/attribution.md)

Global GMTED2010 and SRTM terrain data courtesy of the U.S. Geological Survey.

使用天气接口前请查看 [Open-Meteo 服务条款](https://open-meteo.com/en/terms)。商业用途需要另外确认服务授权。

## 开发与再现

在 macOS 上用 Clang 运行视角测试。安装带 libx264 的 FFmpeg 后，还可以重新生成 README 动图和视频。

```sh
bash test.sh
bash preview.sh
```

主机预览调用与固件相同的山体、风场和昼夜函数，使用 FFmpeg 解码近脊纹理。脚本采样 300 帧并在跨日处混合相同时刻的云场。固件运行时无需播放这些媒体。这里提供的是已经烘焙好的场景输入，未包含 Blender 工程、原始高程和桌面同步服务。

只有修改界面文案时才需要重建字形。安装 Node.js、playwright-core 和 Google Chrome 后，运行 `node labels.cjs "/path/to/SourceHanSansCN-Medium.otf"`，字体文件由你自行提供。修改后检查中文排版与应用分区余量。

## 非商业使用与合作

欢迎个人 DIY、学习、修改和免费分享。请保留署名，修改版请注明变更。预装销售、付费代刷和其他商业使用须先取得书面许可。详见[非商业源码许可协议](LICENSE)及[第三方声明](THIRD_PARTY.md)。这是源码可见的项目，采用自定义非商业许可。

想展示你做的版本，或聊聊商业合作，欢迎到[搞点好玩的](https://goofa.xyz/)留言。
