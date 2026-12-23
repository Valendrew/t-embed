#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
converter=build/fonts/node_modules/.bin/lv_font_conv
test -x "$converter" || npm install --prefix build/fonts --ignore-scripts --no-audit --no-fund lv_font_conv@1.5.3
mkdir -p firmware/ui/fonts
cp /usr/share/doc/fonts-liberation/copyright firmware/ui/fonts/LICENSE
cp /usr/share/doc/fonts-dejavu-core/copyright firmware/ui/fonts/LICENSE-DejaVu
noto=/usr/share/fonts/truetype/noto
cp /usr/share/doc/fonts-noto-core/copyright firmware/ui/fonts/LICENSE-Noto
# Supplement the fallback with individual symbols used in track metadata.
for pair in Mono:13 Sans:19 Sans:27; do
    size=${pair#*:}
    "$converter" --font /usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf \
      --size "$size" --bpp 4 --format lvgl --no-compress --no-kerning --lv-include lvgl.h \
      -r '0x590-0x5ff,0x600-0x6ff,0xfb50-0xfdff,0xfe70-0xfefc,0x2021,0x227c-0x227d,0x25c8,0x25d1,0x2762' \
      --font "$noto/NotoSerifTibetan-Bold.ttf" -r 0xf05,0xf26,0xf58,0xf5a,0xf7a \
      --font "$noto/NotoSansDevanagari-Bold.ttf" -r 0x915 \
      --font "$noto/NotoSansBatak-Regular.ttf" -r 0x1be5,0x1bfc \
      --font "$noto/NotoSansCham-Bold.ttf" -r 0xaa5c \
      --font "$noto/NotoSansNewTaiLue-Regular.ttf" -r 0x1984 \
      --font "$noto/NotoSansGujarati-Bold.ttf" -r 0xa9c \
      --font "$noto/NotoSansTamilSupplement-Regular.ttf" -r 0x11fd7,0x11fe0 \
      --font "$noto/NotoSansKannada-Bold.ttf" -r 0xc8c \
      --font "$noto/NotoSansEgyptianHieroglyphs-Regular.ttf" -r 0x13079 \
      -o "firmware/ui/fonts/rtl_$size.c"
    "$converter" --lv-fallback "rtl_$size" --font "/usr/share/fonts/truetype/liberation/Liberation${pair%:*}-Bold.ttf" \
      --size "$size" --bpp 4 --format lvgl --no-compress --no-kerning --lv-include lvgl.h \
      -r '0x20-0x7e,0xa0-0x17f,0x2013-0x2014,0x2018-0x201d,0x2022,0x2026,0x203a' \
      -o "firmware/ui/fonts/dial_$size.c"
    python3 tools/fit_symbols.py "$size"
done
