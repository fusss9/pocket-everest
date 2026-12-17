#!/usr/bin/env bash
# [INPUT]: Clang、FFmpeg、七份预烘焙资源。
# [OUTPUT]: 首页轻量 GIF、全天 GIF 与原尺寸 MP4。
# [POS]: 主机预览入口，使用独立的临时目录和板端函数。
# [PROTOCOL]: Update this header on change, then check AGENTS.md
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p docs
d=build/check14
mkdir -p "$d"
echo '#define IRAM_ATTR' > "$d/esp_attr.h"
echo '#define ESP_LOGI(...) ((void)0)' > "$d/esp_log.h"
printf '#include <stdlib.h>\n#define heap_caps_malloc(n,f) malloc(n)\n' > "$d/esp_heap_caps.h"
for asset in light banks wind plume; do
  name="_binary_day_${asset}_bin"
  printf '.globl %s_start\n.globl %s_end\n%s_start:\n.incbin "main/day_%s.bin"\n%s_end:\n' "$name" "$name" "$name" "$asset" "$name"
done > "$d/pack.S"
ffmpeg -v error -y -i main/day_ledge.jpg -pix_fmt rgb565le -f rawvideo "$d/ridge.raw"
clang -O2 -DEVEREST_DAY=1 -I"$d" -Imain preview.c main/mesh.c main/day.c main/summit_wind.c "$d/pack.S" -lm -o "$d/check"
"$d/check"
ffmpeg -v error -y -f rawvideo -pixel_format rgb565le -video_size 460x460 -framerate 25 -i "$d/day.raw" \
  -filter_complex "fps=25/2,scale=320:320:flags=lanczos,format=rgb24,split[a][b];[a]palettegen=max_colors=128:stats_mode=single[p];[b][p]paletteuse=new=1:dither=bayer:bayer_scale=4" \
  -loop 0 docs/everest-day.gif
ffmpeg -v error -y -f rawvideo -pixel_format rgb565le -video_size 460x460 -framerate 25 -i "$d/day.raw" \
  -c:v libx264 -crf 16 -pix_fmt yuv420p -movflags +faststart docs/everest-day.mp4
ffmpeg -v error -y -f rawvideo -pixel_format rgb565le -video_size 460x460 -framerate 25 -i "$d/day.raw" \
  -filter_complex "fps=8,scale=256:256:flags=lanczos,format=rgb24,split[a][b];[a]palettegen=max_colors=160[p];[b][p]paletteuse=dither=bayer:bayer_scale=4" \
  -loop 0 docs/everest-preview.gif
