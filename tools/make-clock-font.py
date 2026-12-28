#!/usr/bin/env python3
"""Makes main/font_clock.c: large digits for the plain clock screen, from the
Montserrat that comes with LVGL. Only needed to change the size. Needs Pillow.

  tools/make-clock-font.py Montserrat-Medium.ttf SIZE > main/font_clock.c
"""
import sys
from PIL import Image, ImageDraw, ImageFont

path, size = sys.argv[1], int(sys.argv[2])
font = ImageFont.truetype(path, size)
data, glyphs = [], []
for ch in "-0123456789:":
    base = size                      # baseline inside a roomy canvas
    img = Image.new("L", (size * 2, size * 2))
    ImageDraw.Draw(img).text((size // 2, base), ch, font=font, fill=255, anchor="ls")
    x0, y0, x1, y1 = img.getbbox()
    px = [min(15, (v + 8) // 17) for v in img.crop((x0, y0, x1, y1)).tobytes()]
    px += [0] * (len(px) % 2)
    glyphs.append((len(data), round(font.getlength(ch) * 16), x1 - x0, y1 - y0, x0 - size // 2, base - y1, ch))
    data += [px[i] << 4 | px[i + 1] for i in range(0, len(px), 2)]
top = max(g[3] + g[5] for g in glyphs)
low = max(0, -min(g[5] for g in glyphs))
print(f"""/* Digits, ':' and '-' of Montserrat Medium at {size} px. Made by
 * tools/make-clock-font.py; don't edit. Font license: third_party/montserrat. */
#include "lvgl.h"

static const uint8_t bitmap[] = {{""")
for i in range(0, len(data), 20):
    print("    " + ",".join(f"0x{b:02x}" for b in data[i:i + 20]) + ",")
print("};\n\nstatic const lv_font_fmt_txt_glyph_dsc_t glyphs[] = {\n    { 0 },")
for o, adv, w, h, x, y, ch in glyphs:
    print(f"    {{ .bitmap_index = {o}, .adv_w = {adv}, .box_w = {w}, .box_h = {h}, .ofs_x = {x}, .ofs_y = {y} }},   /* {ch} */")
print(f"""}};

static const lv_font_fmt_txt_cmap_t cmaps[] = {{
    {{ .range_start = '-', .range_length = 1, .glyph_id_start = 1, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY }},
    {{ .range_start = '0', .range_length = 11, .glyph_id_start = 2, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY }},
}};

static const lv_font_fmt_txt_dsc_t dsc = {{
    .glyph_bitmap = bitmap, .glyph_dsc = glyphs, .cmaps = cmaps, .cmap_num = 2, .bpp = 4,
}};

const lv_font_t font_clock = {{
    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,
    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,
    .line_height = {top + low},
    .base_line = {low},
    .dsc = &dsc,
}};""")
