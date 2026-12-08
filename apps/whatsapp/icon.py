#!/usr/bin/env python3
"""Draws the 144x80 menu icon: a green chat bubble with "WA"."""
import sys
from PIL import Image, ImageDraw, ImageFont

im = Image.new("RGB", (144, 80), (18, 32, 48))
d = ImageDraw.Draw(im)
d.rounded_rectangle((4, 4, 139, 75), 14, fill=(24, 44, 64), outline=(37, 211, 102), width=2)
d.ellipse((44, 10, 100, 62), fill=(37, 211, 102))
d.polygon([(50, 52), (42, 70), (62, 59)], fill=(37, 211, 102))
try:
    font = ImageFont.truetype("DejaVuSans-Bold.ttf", 20)
except OSError:
    font = ImageFont.load_default()
d.text((72, 36), "WA", fill=(255, 255, 255), font=font, anchor="mm")
im.save(sys.argv[1], optimize=False)
