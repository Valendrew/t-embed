"""Fit supplemental glyphs to the primary LVGL font's fixed line box."""
import re
import sys
from pathlib import Path

size = sys.argv[1]
primary = Path(f"firmware/ui/fonts/dial_{size}.c").read_text()
fallback = Path(f"firmware/ui/fonts/rtl_{size}.c")
source = fallback.read_text()
bottom = -int(re.search(r"\.base_line = (\d+)", primary)[1])
top = bottom + int(re.search(r"\.line_height = (\d+)", primary)[1])
codes = iter(int(c, 16) for c in re.findall(r"/\* U\+([0-9A-F]+)", source))
metrics = {}


def fit(match):
    line = match[0]
    if "reserved" in line:
        return line
    code = next(codes)
    if not (0x900 <= code < 0xfb50 or code > 0xfefc):
        return line
    g = {k: int(v) for k, v in re.findall(r"\.(\w+) = (-?\d+)", line)}
    metrics[code] = g
    x = g["ofs_x"]
    y = max(bottom, min(g["ofs_y"], top - g["box_h"]))
    # LVGL has no Tibetan mark positioning. Anchor the zero-advance vowel
    # over the preceding tsha and leave room for its upward stroke.
    if code == 0xf5a:
        y = bottom
    if code == 0xf7a:
        base = metrics[0xf5a]
        x = -((base["adv_w"] + 8) // 16) + (base["box_w"] - g["box_w"]) // 2
        y = top - g["box_h"]
    return re.sub(r"\.ofs_x = -?\d+, \.ofs_y = -?\d+", f".ofs_x = {x}, .ofs_y = {y}", line)


result = re.sub(r"    \{\.bitmap_index = .*", fit, source)
assert next(codes, None) is None and 0xf7a in metrics
fallback.write_text(result)
