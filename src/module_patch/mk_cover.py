#!/usr/bin/env python3
"""Test cover picture for the desk phone: 200x200 JPEG, coloured pattern with the text "COVER FROM PHONE".
Output: out/cover_phone.jpg (the desk phone serves this file over its cover-art OBEX server).
`mk_cover.py 2` makes the second picture out/cover_phone2.jpg (other colours, text "SONG 2 COVER") for the desk
phone's second song; the first picture is not touched by that."""
import os, sys
from PIL import Image, ImageDraw, ImageFont
here = os.path.dirname(os.path.abspath(__file__))
two = len(sys.argv) > 1 and sys.argv[1] == "2"
im = Image.new("RGB", (200, 200)); px = im.load()
for y in range(200):
    for x in range(200):
        px[x, y] = ((x * 255) // 199, (y * 255) // 199, ((x ^ y) * 3) & 255 if ((x // 25 + y // 25) & 1) else 255 - (x + y) * 255 // 398)
if two:
    for y in range(200):
        for x in range(200):
            r, g, b = px[x, y]; px[x, y] = (b, 255 - r, g // 2 + 60)
d = ImageDraw.Draw(im)
try: f = ImageFont.truetype("/System/Library/Fonts/Helvetica.ttc", 22)
except Exception: f = ImageFont.load_default()
for i, t in enumerate(("SONG 2", "COVER", "PHONE") if two else ("COVER", "FROM", "PHONE")):
    w = d.textlength(t, font=f); y = 55 + 32 * i
    d.rectangle((100 - w / 2 - 6, y - 2, 100 + w / 2 + 6, y + 26), fill=(0, 0, 0))
    d.text((100 - w / 2, y), t, font=f, fill=(255, 255, 255))
out = os.path.join(here, "out", "cover_phone2.jpg" if two else "cover_phone.jpg")
for q in (92, 88, 84, 80, 75, 70, 60, 50):
    im.save(out, "JPEG", quality=q)
    if os.path.getsize(out) <= 20000: break
print(out, os.path.getsize(out), "bytes, quality", q)
