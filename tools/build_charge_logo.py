#!/usr/bin/env python3
"""Build release/logo-pspphone.bin:
- Frames 0 & 38: white-background 'PSP PHONE' boot splash (PSP Gameboot style)
- Frames 1, 2, 3, 25..35, 37: clean flat PSP-style off-mode charging battery
"""
from pathlib import Path
import struct
import zlib

from PIL import Image, ImageDraw, ImageFont

root = Path(__file__).resolve().parents[1]
stock = (root / "firmware/logo.bin").read_bytes()
payload = stock[512:]
count, end = struct.unpack_from("<II", payload)
offsets = (*struct.unpack_from(f"<{count}I", payload, 8), end)
assert stock[:4] == bytes.fromhex("88168858") and stock[8:12] == b"LOGO"
assert count == 39 and end == len(payload) and offsets[0] == 8 + 4 * count
frames = [payload[a:b] for a, b in zip(offsets, offsets[1:])]


def pack_rgb565(image: Image.Image) -> bytes:
    packed = bytearray(image.width * image.height * 2)
    for pos, (r, g, b) in enumerate(image.getdata()):
        struct.pack_into("<H", packed, 2 * pos, ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3))
    return zlib.compress(packed, 9)


def load_font(size: int, bold: bool = True):
    cands = (
        [
            "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
            str(root / "sdk/sysroot-armv7/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf"),
        ]
        if bold
        else [
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
            str(root / "sdk/sysroot-armv7/usr/share/fonts/dejavu/DejaVuSans.ttf"),
        ]
    )
    for p in cands:
        if Path(p).exists():
            return ImageFont.truetype(p, size)
    return ImageFont.load_default()


# 1. Boot splash (frames 0 and 38): crisp white PSP Gameboot-style "PSP PHONE"
splash = Image.new("RGB", (720, 1280), "#ffffff")
pen = ImageDraw.Draw(splash)
# Subtle top/bottom PlayStation accent bars
pen.rectangle((0, 0, 719, 10), fill="#1b66c9")
pen.rectangle((0, 1270, 719, 1279), fill="#1b66c9")
# Soft horizontal highlight band behind logo (like PSP Gameboot)
for dy in range(-120, 121):
    t = 1.0 - abs(dy) / 121.0
    c = int(255 - 14 * (t * t))
    pen.line((0, 620 + dy, 719, 620 + dy), fill=(c, min(255, c + 6), 255))

f_big = load_font(112, bold=True)
f_mid = load_font(54, bold=True)
f_sub = load_font(24, bold=False)

# Draw "PSP" in crisp dark slate + "PHONE" in PlayStation blue
t1 = "PSP"
b1 = pen.textbbox((0, 0), t1, font=f_big)
w1 = b1[2] - b1[0]
pen.text(((720 - w1) // 2, 520), t1, font=f_big, fill="#101828")

# Thin metallic blue rule
pen.rounded_rectangle((170, 650, 550, 656), 3, fill="#1b66c9")

t2 = "P H O N E"
b2 = pen.textbbox((0, 0), t2, font=f_mid)
w2 = b2[2] - b2[0]
pen.text(((720 - w2) // 2, 676), t2, font=f_mid, fill="#1b66c9")

t3 = "PLAYSTATION PORTABLE OS  •  78P01"
b3 = pen.textbbox((0, 0), t3, font=f_sub)
w3 = b3[2] - b3[0]
pen.text(((720 - w3) // 2, 1140), t3, font=f_sub, fill="#64748b")

splash_z = pack_rgb565(splash)
frames[0] = splash_z
frames[38] = splash_z

# 2. Off-mode charging battery frames (1, 2, 3, 25..35, 37) in clean flat PSP style
for index in (1, 2, 3, *range(25, 36), 37):
    image = Image.new("RGB", (720, 1280), "#000000")
    pen = ImageDraw.Draw(image)
    # Battery cap + outer frame
    pen.rounded_rectangle((322, 470, 397, 498), 8, fill="#ecf8ff")
    pen.rounded_rectangle((260, 496, 459, 896), 20, outline="#ecf8ff", width=8)
    if index == 2:
        # Charging bolt icon
        pen.polygon(
            [(374, 595), (310, 725), (354, 725), (342, 825), (412, 688), (366, 688)],
            fill="#ffd65a",
        )
    else:
        if index == 37:
            level, col = 100, "#55dfaf"
        elif index == 3:
            level, col = 8, "#ff5a50"
        elif index in (1, 35):
            level, col = 14, "#61b8ee"
        else:
            level, col = 10 + (index - 25) * 9, "#61b8ee"
        level = max(5, min(100, level))
        top = 878 - (364 * level) // 100
        pen.rounded_rectangle((278, top, 441, 878), 10, fill=col)
    # Small subtle "PSP PHONE" label below battery
    lbl = "CARICA COMPLETA" if index == 37 else ("BATTERIA SCARICA" if index == 3 else "PSP PHONE")
    bl = pen.textbbox((0, 0), lbl, font=f_sub)
    pen.text(((720 - (bl[2] - bl[0])) // 2, 938), lbl, font=f_sub, fill="#94a3b8")
    frames[index] = pack_rgb565(image)

offset = 8 + 4 * count
table = []
for frame in frames:
    table.append(offset)
    offset += len(frame)
header = bytearray(stock[:512])
struct.pack_into("<I", header, 4, offset)
output = bytes(header) + struct.pack(f"<{count + 2}I", count, offset, *table) + b"".join(frames)
assert len(output) <= 0x800000
(root / "release/logo-pspphone.bin").write_bytes(output)
print(f"Wrote release/logo-pspphone.bin ({len(output)} bytes)")
