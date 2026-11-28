#!/usr/bin/env python3
"""Turns your profile picture into src/icons/avatar.c for the Dashboard's Profile page.

    python3 scripts/make_avatar.py ~/Downloads/me.jpg

Crops the middle square, shrinks it to 80 x 80 and cuts it round (soft edge in the alpha
plane, so LVGL needs no mask). The output is LVGL RGB565A8 like the token icons. The file
is in .gitignore: your face stays in your own build, not in the public repo.
Needs Pillow (pip install pillow).
"""
import sys
from pathlib import Path

from PIL import Image, ImageDraw

SIZE = 80
OUT = Path(__file__).resolve().parent.parent / "src" / "icons" / "avatar.c"


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    img = Image.open(sys.argv[1]).convert("RGB")
    side = min(img.size)
    left, top = (img.width - side) // 2, (img.height - side) // 2
    img = img.crop((left, top, left + side, top + side)).resize((SIZE, SIZE), Image.LANCZOS)
    # Round mask, drawn 4x bigger and shrunk: a smooth edge.
    big = Image.new("L", (SIZE * 4, SIZE * 4), 0)
    ImageDraw.Draw(big).ellipse((0, 0, SIZE * 4 - 1, SIZE * 4 - 1), fill=255)
    mask = big.resize((SIZE, SIZE), Image.LANCZOS)

    colours, alpha = bytearray(), bytearray()
    for y in range(SIZE):
        for x in range(SIZE):
            r, g, b = img.getpixel((x, y))
            v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
            colours += bytes((v & 0xFF, v >> 8))  # little end first
            alpha.append(mask.getpixel((x, y)))
    data = colours + alpha
    rows = ",\n".join(
        "  " + ", ".join(f"0x{b:02x}" for b in data[i:i + 16]) for i in range(0, len(data), 16))
    OUT.write_text(f"""// Made by scripts/make_avatar.py from your own picture. Not in git (see .gitignore).
#ifdef BLEND_CYD
#include "avatar.h"

static const uint8_t avatar_data[] = {{
{rows}
}};
static const lv_image_dsc_t avatar = {{
  .header = {{.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_RGB565A8,
             .flags = 0, .w = {SIZE}, .h = {SIZE}, .stride = {SIZE * 2}}},
  .data_size = sizeof(avatar_data),
  .data = avatar_data,
}};
const lv_image_dsc_t* profileAvatar(void) {{ return &avatar; }}
#endif
""")
    print(f"wrote {OUT} ({len(data)} bytes of picture)")


if __name__ == "__main__":
    main()
