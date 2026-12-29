#!/usr/bin/env python3
"""Contact sheet for a cockpit review: default.png at the start of each round, plus the final.

Usage: contact_sheet.py reviews/<hull>   ->  reviews/<hull>/contact-sheet.png (3 columns)
"""
import os, re, sys
from PIL import Image, ImageDraw, ImageFont

base = sys.argv[1]
rounds = sorted((int(m.group(1)), d) for d in os.listdir(base) if (m := re.fullmatch(r"round-(\d+)", d)))
cells = [(os.path.join(base, d, "default.png"), f"Round {n} (start)") for n, d in rounds]
if os.path.exists(os.path.join(base, "final", "default.png")):
    cells.append((os.path.join(base, "final", "default.png"), "Final"))
cells = [c for c in cells if os.path.exists(c[0])]
if not cells: sys.exit("no default.png shots found")
W, H, pad, cols = 512, 384, 28, 3
rows = (len(cells) + cols - 1) // cols
sheet = Image.new("RGB", (W * cols, (H + pad) * rows), (18, 18, 20))
dr = ImageDraw.Draw(sheet)
try: font = ImageFont.truetype("DejaVuSans-Bold.ttf", 18)
except OSError: font = ImageFont.load_default()
for k, (f, label) in enumerate(cells):
    x, y = (k % cols) * W, (k // cols) * (H + pad)
    sheet.paste(Image.open(f).convert("RGB").resize((W, H)), (x, y + pad))
    dr.text((x + 8, y + 4), label, fill=(255, 220, 90), font=font)
out = os.path.join(base, "contact-sheet.png")
sheet.save(out)
print(out, sheet.size)
