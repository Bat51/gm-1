# SPDX-License-Identifier: GPL-3.0-only
# L icone de GM-1 (docs/img/icone.png) : le logo du demarrage (anim.c, "GM-1" en gros points de la police 5 x 7)
# sur la teinte verte du LCD virtuel (lcdv.c).
#   python3 tools/captures/make_icon.py app/fonts.h docs/img/icone.png 512 [tag]   (tag : "GENERAL MIDI" dessous)
import re, sys
from PIL import Image, ImageDraw, ImageFilter
src, out, size = sys.argv[1], sys.argv[2], int(sys.argv[3])
WITH_TAG = len(sys.argv) > 4 and sys.argv[4] == 'tag'
fonts = open(src).read()
rows = re.findall(r'\{((?:\s*0x[0-9A-Fa-f]{2}\s*,?){7})\}', fonts[fonts.index('FONT5['):])
FONT5 = [[int(v, 16) for v in re.findall(r'0x[0-9A-Fa-f]{2}', r)] for r in rows]
glyph = lambda ch: FONT5[ord(ch) - 32]
LOGO = [[0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F], [0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11],
        [0x00, 0x00, 0x00, 0x0E, 0x00, 0x00, 0x00], [0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E]]
BG, INK = (0x9b, 0xbc, 0x0f), (0x0f, 0x38, 0x0f)
S = 4 * size                                   # supersampled, downscaled at the end
im = Image.new('RGB', (S, S), BG); d = ImageDraw.Draw(im)
def bits(glyphs):                              # list of 7-row glyphs -> set of (col,row) lit dots, 1 col gap
    on = set()
    for g, rws in enumerate(glyphs):
        for r, v in enumerate(rws):
            for c in range(5):
                if v >> (4 - c) & 1: on.add((g * 6 + c, r))
    return on, len(glyphs) * 6 - 1
def draw(on, cols, x0, y0, pitch, dot, grid=True):
    for cy in range(7):
        for cx in range(cols):
            x, y = x0 + cx * pitch, y0 + cy * pitch
            if (cx, cy) in on: d.rectangle([x, y, x + dot - 1, y + dot - 1], fill=INK)
            elif grid: d.rectangle([x, y, x + dot - 1, y + dot - 1], fill=tuple(int(b * 0.955 + i * 0.045) for b, i in zip(BG, INK)))
logo, lc = bits(LOGO)
tag, tc = bits([glyph(ch) for ch in 'GENERAL MIDI'])
pitch = int(S * (0.80 if WITH_TAG else 0.86) / lc); dot = int(pitch * 0.8)
lw, lh = lc * pitch - (pitch - dot), 7 * pitch - (pitch - dot)
tp = int(S * 0.80 / tc); tdot = int(tp * 0.8)
tw, th = tc * tp - (tp - tdot), 7 * tp - (tp - tdot)
gap = int(S * 0.08)
if WITH_TAG:
    top = (S - (lh + gap + th)) // 2
    draw(logo, lc, (S - lw) // 2, top, pitch, dot)
    draw(tag, tc, (S - tw) // 2, top + lh + gap, tp, tdot)
else:
    draw(logo, lc, (S - lw) // 2, (S - lh) // 2, pitch, dot)
# soft LCD shading: darker towards the corners
sh = Image.new('L', (S, S), 0); ImageDraw.Draw(sh).ellipse([-S * 0.2, -S * 0.2, S * 1.2, S * 1.2], fill=255)
sh = sh.filter(ImageFilter.GaussianBlur(S * 0.12))
im = Image.composite(im, Image.blend(im, Image.new('RGB', (S, S), INK), 0.18), sh)
im = im.resize((size, size), Image.LANCZOS)
im.save(out, optimize=True)
print(out, im.size)
