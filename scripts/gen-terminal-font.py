#!/usr/bin/env python3
"""Rasterize DejaVu Sans Mono into compact 4-bit coverage tables."""
import sys
from PIL import Image, ImageDraw, ImageFont
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"
with open(sys.argv[1], "w") as f:
    f.write("/* Generated from DejaVu Sans Mono; see accompanying font license. */\n")
    for size, w, h in [(26, 16, 34), (17, 11, 23)]:
        font = ImageFont.truetype(FONT, size)
        f.write(f"static const unsigned char terminal_{size}[95][{(w*h+1)//2}] = {{\n")
        for c in range(32, 127):
            img = Image.new("L", (w,h))
            d = ImageDraw.Draw(img)
            d.text((0, h-7 if size==26 else h-5), chr(c), font=font, fill=255, anchor="ls")
            values = [(v*15+127)//255 for v in img.getdata()]
            if len(values)%2: values.append(0)
            data = [(a<<4)|b for a,b in zip(values[::2],values[1::2])]
            f.write("    {"+",".join(map(str,data))+"},\n")
        f.write("};\n")
