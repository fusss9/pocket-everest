#!/usr/bin/env bash
# [INPUT]: Clang 和主机端测试用例。
# [OUTPUT]: 手持视角、回程校正与预测测试结果。
# [POS]: 不依赖 ESP-IDF，不需要连接设备。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build
flags=(-std=c11 -O2 -Wall -Wextra -Werror)
clang "${flags[@]}" check-observer.c main/pose.c main/personal.c main/personal_draw.c -lm -o build/check-observer
build/check-observer
clang "${flags[@]}" check-lead.c main/lead.c -lm -o build/check-lead
build/check-lead
