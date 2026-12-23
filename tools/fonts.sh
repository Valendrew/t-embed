#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
converter=build/fonts/node_modules/.bin/lv_font_conv
test -x "$converter" || npm install --prefix build/fonts --ignore-scripts --no-audit --no-fund lv_font_conv@1.5.3
mkdir -p src/fonts
cp /usr/share/doc/fonts-liberation/copyright src/fonts/LICENSE
cp /usr/share/doc/fonts-dejavu-core/copyright src/fonts/LICENSE-DejaVu
for pair in Mono:13 Sans:19 Sans:27; do
    size=${pair#*:}
    "$converter" --font /usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf \
      --size "$size" --bpp 4 --format lvgl --no-compress --no-kerning --lv-include lvgl.h \
      -r '0x590-0x5ff,0x600-0x6ff,0xfb50-0xfdff,0xfe70-0xfefc' -o "src/fonts/rtl_$size.c"
    "$converter" --lv-fallback "rtl_$size" --font "/usr/share/fonts/truetype/liberation/Liberation${pair%:*}-Bold.ttf" \
      --size "$size" --bpp 4 --format lvgl --no-compress --no-kerning --lv-include lvgl.h \
      -r '0x20-0x7e,0xa0-0x17f,0x2013-0x2014,0x2018-0x201d,0x2022,0x2026,0x203a' \
      -o "src/fonts/dial_$size.c"
done
