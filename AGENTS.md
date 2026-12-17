# 搞点好玩的 · 口袋宇宙系列 · 珠穆朗玛峰

ESP-IDF 6.1.0 + C。面向 ESP32-S31 的独立固件。公开目录仅包含非商业授权的珠峰版本与第三方声明。

- [main/](main/AGENTS.md) 包含板端实现和七份运行资源。
- [docs/](docs/AGENTS.md) 记录预览和第三方许可文件。
- README.md 和 README.en.md 用中英文说明操作、安装、构建和许可。
- LICENSE、THIRD_PARTY.md 分别限定原创内容与外部依赖的使用边界。
- CMakeLists.txt 指定目标。sdkconfig.defaults、partitions.hifi.csv 和 dependencies.lock 分别配置硬件、分区和依赖。
- provision.py 通过串口配网。不要提交密码、私钥或设备备份。
- labels.cjs 将中文提示和数字光栅化到 main/labels.h。
- test.sh 运行 check-observer.c 的握持与回正测试、check-lead.c 的预测测试。
- preview.sh 将 preview.c 调用板端渲染器生成的帧编码为 GIF 和 MP4。
- .gitignore 排除构建目录与私有数据，保留运行资源。

[PROTOCOL]: Update this header on change, then check AGENTS.md
