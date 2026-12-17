<h1 align="center">Pocket Everest</h1>

<p align="center"><a href="README.md">简体中文</a> · <strong>English</strong></p>

<p align="center">
  <strong>A day on Everest, inside a two-inch display.</strong><br>
  Tilt your wrist to look past the nearest ridge. Hold still and watch the clouds drift by.<br>
  <strong>鱼鹰光电 HiFi Player (ESP32-S31)</strong> · Motion parallax · Day and night · Four seasons · Offline
</p>

<p align="center">
  <a href="https://goofa.xyz/"><strong>Goofa · Pocket Universe ↗ goofa.xyz</strong></a><br>
  <a href="https://goofa.xyz/flash?work=everest&amp;board=hifi">Web flasher</a> · <a href="#controls">Controls</a> · <a href="https://goofa.xyz/blog/everest-gyro">Design notes (Chinese)</a> · <a href="#build">Build</a>
</p>

<p align="center"><a href="LICENSE"><img src="./docs/badges.svg" alt="V18.2 · ESP32-S31 · ESP-IDF 6.1.0 · Non-commercial"></a></p>

<p align="center"><img src="./docs/everest-preview.gif" width="256" height="256" alt="Everest from sunrise to starlight"></p>

<p align="center"><sub>A day in 12 seconds · Rendered offline with the firmware renderer · <a href="docs/everest-day.mp4">460 × 460 video</a> · <a href="docs/everest-day.gif">Larger GIF</a></sub></p>

<h3 align="center">Get started in three steps</h3>

| 1 · Connect | 2 · Flash | 3 · Explore |
| :---: | :---: | :---: |
| Connect the 鱼鹰光电 HiFi Player to your computer with a USB data cable. | Open the [web flasher](https://goofa.xyz/flash?work=everest&board=hifi) in desktop Chrome or Edge. Select 珠穆朗玛峰 V18.2 and connect USB. | After boot, let the device rest for one second. Tilt it, then double-tap to see the summit. |

> Flashing replaces the current app. Choose backup before writing if you want to restore it later. Stop if the flasher reports an incompatible partition table.

## Controls

| Gesture | Result |
| --- | --- |
| Tilt and hold | Look past the foreground ridge while clouds keep moving. |
| Double-tap | Zoom to the summit at 8,848.86 m. Repeat to return. |
| Swipe left or right | Cycle between a 90-second day, a 5-minute day, real time and a 30-second day. |
| Swipe up or down | Move later or earlier. Adjusting real time starts a loop. |
| Hold the screen for about 0.7 seconds | Cycle through spring, summer, autumn, winter and automatic mode. |
| Press the lower button | Set the current pose as the front view. |
| Hold the button for one second and release | Record viewing angles or a stand position. |

## How it works

The six-axis IMU measures device motion. The firmware estimates the neutral grip and reprojects terrain from an off-axis viewpoint while keeping the glass stationary. Moving your head alone has no effect. Cloud layers drift independently. Lighting, snow and wind use precomputed assets.

## Optional Wi-Fi

The scene runs offline. Wi-Fi provides clock sync and weather estimates. Desktop motion sync is disabled in this public build. Close the serial monitor, install pyserial and substitute the USB serial number and network name below.

```sh
python3 -m serial.tools.list_ports -v
python3 provision.py USB_SERIAL "Wi-Fi name"
```

Enter the password when prompted. Keep provisioned device backups private. [Open-Meteo](https://open-meteo.com/) estimates are licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Check the [service terms](https://open-meteo.com/en/terms). The simulated sky and snow do not represent measured conditions. Do not use these estimates for climbing decisions.

## Build

The target has 16 MiB flash, octal PSRAM, a 460 × 460 CO5300 display, CST820 touch and a QMI8658 IMU. Check [wiring](main/board.h) and [partitions](partitions.hifi.csv) before flashing. This image is incompatible with ESP32-S3 and ESP32-P4.

Activate ESP-IDF 6.1.0 with its RISC-V tools. The first build downloads dependencies.

```sh
git clone https://github.com/fusss9/pocket-everest.git
cd pocket-everest
idf.py build
```

The 4 MiB app partition holds the firmware and seven baked assets. Never write the app-only `build/everest.bin` at offset zero. After backing up and verifying compatibility, run `idf.py -p PORT flash monitor` with your serial port to write the bootloader, partition table and app.

## Development

Start with [pose estimation](main/pose.c), [recentering](main/view_center.h), [projection](main/mesh.c), [daylight](main/day.c) or [summit wind](main/summit_wind.c). On macOS, run `bash test.sh` with Clang. Run `bash preview.sh` with FFmpeg and libx264 to encode the 300 host-rendered samples. Preview timing does not measure device performance. The Blender project, raw elevation data and desktop sync service are excluded.

## Credits and license

Terrain adapted from [Mapzen Terrain Tiles](https://registry.opendata.aws/terrain-tiles/). [Attribution](https://github.com/tilezen/joerd/blob/master/docs/attribution.md). Global GMTED2010 and SRTM terrain data courtesy of the U.S. Geological Survey.

Personal DIY, study, modification and free non-commercial redistribution are allowed with attribution and a notice of changes. Commercial use requires prior written permission. See the [non-commercial source license](LICENSE) and [third-party notices](THIRD_PARTY.md). Contact [Goofa](https://goofa.xyz/) for collaboration.
