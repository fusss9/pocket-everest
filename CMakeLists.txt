# [INPUT]: ESP-IDF 6.1 与 ESP32-S31 工具链
# [OUTPUT]: everest.bin
# [POS]: 独立 HiFi 目标，不复用鱼缸构建目录
# [PROTOCOL]: Update this header on change, then check AGENTS.md
cmake_minimum_required(VERSION 3.22)
set(IDF_TARGET esp32s31)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(everest)
