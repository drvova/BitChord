"""What is printed on the phone: its camera's glass, 4096 dots across, and the two lines on the ring round it.
python decals.py FOLDER"""
import sys
import numpy as np, cv2
from PIL import Image, ImageDraw, ImageFont

out = sys.argv[1]
SERIF, SANS = "/usr/share/fonts/truetype/dejavu/DejaVuSerif-Bold.ttf", "/usr/share/fonts/opentype/inter/Inter-SemiBold.otf"
N = 4096
K = N / 276.0                      # dots of the drawing the phone is measured off
y, x = np.mgrid[0:N, 0:N].astype(np.float32)
x = (x + .5) / K - 138; y = 138 - (y + .5) / K
pic = np.zeros((N, N, 3), np.float32) + np.array([5, 5, 6], np.float32)

def lay(mask, colour):
    global pic
    m = np.clip(mask, 0, 1)[..., None]
    pic = pic * (1 - m) + np.asarray(colour, np.float32) * m
def disc(d, r): return (r - d) * K + .5
def line(d, r, w): return (w / 2 - abs(d - r)) * K + .5
def around(cx, cy): return np.hypot(x - cx, y - cy), np.arctan2(y - cy, x - cx)

LENSES = [(-56, 51), (56, 51), (-48, -52), (48, -52)]
for cx, cy in LENSES:
    d, a = around(cx, cy)
    lay(line(d, 33.0, .35), (46, 46, 49))

# The first looks into its shutter: a cone, brushed round.
d, a = around(*LENSES[0])
grain = .5 + .5 * np.sin(a * 2 + .7)
rings = .5 + .5 * np.sin(d * 9.0)
lay(disc(d, 21), (np.stack([18 + 26 * grain + 5 * rings] * 3, -1)))
for k in range(9):                 # its blades
    t = k * 2 * np.pi / 9
    e = (x - LENSES[0][0]) * np.cos(t) + (y - LENSES[0][1]) * np.sin(t) - 4.6
    s = -(x - LENSES[0][0]) * np.sin(t) + (y - LENSES[0][1]) * np.cos(t)
    lay(line(e, 0, .16) * (s > 0) * (s < 8) * (d < 12), (9, 9, 10))
lay(disc(d, 4.6), (3, 3, 4)); lay(line(d, 21, .4), (52, 52, 55))

# The second is the long one, which sees round a corner through a window.
cx, cy = LENSES[1]
def box(w, h, r): return np.hypot(np.maximum(abs(x - cx) - w + r, 0), np.maximum(abs(y - cy) - h + r, 0)) + np.minimum(np.maximum(abs(x - cx) - w + r, abs(y - cy) - h + r), 0) - r
b = box(21, 24, 6)
lay(-b * K + .5, (11, 11, 13)); lay((.45 - abs(b)) * K + .5, (56, 57, 61))
b = box(18.4, 21.2, 4.5); lay(-b * K + .5, (6, 7, 10)); lay((.2 - abs(b)) * K + .5, (30, 32, 38))
d, a = around(cx, cy)
lay(disc(d, 16.5), (5, 8, 15)); lay(line(d, 16.5, .5), (38, 42, 50))
for px, py, r, c in [(-7, 6, 11, (34, 92, 150)), (6, -5, 13, (30, 78, 128)), (2, 1, 7, (18, 40, 88))]:
    q = np.hypot(x - cx - px, y - cy - py); q2 = np.hypot(x - cx - px * .1, y - cy - py * .1)
    lay(np.clip((r - q) / 4, 0, 1) * np.clip((q2 - r * .62) / 3, 0, 1) * (d < 16) * .8, c)

# The main one: element after element, each with its own coat.
d, a = around(*LENSES[2])
lay(disc(d, 21), (27, 27, 29)); lay(line(d, 21, .4), (58, 58, 61)); lay(line(d, 18.6, .2), (15, 15, 16)); lay(line(d, 16.8, .2), (15, 15, 16))
for r, c in [(14.2, (44, 47, 52)), (13.4, (7, 9, 14)), (11.6, (18, 40, 62)), (10.9, (6, 8, 13)), (8.4, (30, 26, 66)), (7.8, (5, 6, 11)), (4.6, (14, 44, 50)), (4.1, (2, 2, 4))]: lay(disc(d, r), c)
lay(np.clip(np.cos(a - .8), 0, 1) ** 3 * np.clip((13 - d) / 2, 0, 1) * np.clip((d - 8.2) / 3, 0, 1) * .75, (70, 150, 190))
lay(np.clip(np.cos(a + 2.3), 0, 1) ** 4 * np.clip((11 - d) / 2, 0, 1) * np.clip((d - 5) / 3, 0, 1) * .6, (120, 84, 190))

# The wide one.
d, a = around(*LENSES[3])
lay(disc(d, 22.5), (21, 21, 23)); lay(line(d, 22.5, .4), (54, 54, 57))
for r in np.arange(12, 22, 1.15): lay(line(d, r, .16), (12, 12, 13))
for r, c in [(9.6, (40, 42, 46)), (8.9, (6, 7, 10)), (6.6, (34, 44, 58)), (6.1, (5, 6, 9)), (3.4, (60, 74, 90)), (2.8, (2, 2, 4))]: lay(disc(d, r), c)

# What listens, over them, and what measures light, below.
lay(disc(around(0, 101)[0], 2.3), (1, 1, 1)); lay(line(around(0, 101)[0], 2.5, .3), (34, 34, 36))
d, a = around(0, -112)
lay(disc(d, 5.2), (26, 26, 28)); lay(line(d, 5.2, .3), (50, 50, 52))
for dx, dy in [(-1.4, .7), (1.5, -.3), (-.1, -1.7)]: lay(disc(np.hypot(x - dx, y + 112 - dy), .75), (120, 118, 104))

img = Image.fromarray(np.clip(pic, 0, 255).astype(np.uint8)).convert("RGB")

def words(text, font, w, h, fill, gap=0.0):
    """The words by themselves, `w` by `h`, whatever shape the letters had."""
    f = ImageFont.truetype(font, 400)
    wide = int(sum(f.getlength(c) + gap * 400 for c in text)) + 200
    m = Image.new("L", (wide, 700)); g = ImageDraw.Draw(m); at = 100.0
    for c in text: g.text((at, 80), c, font=f, fill=255); at += f.getlength(c) + gap * 400
    m = m.crop(m.getbbox()).resize((int(w), int(h)), Image.LANCZOS)
    return Image.new("RGB", m.size, fill), m

def dot(px, py): return int((px + 138) * K), int((138 - py) * K)
# The blue shield, hollow at its foot.
sh = Image.new("L", (N, N)); g = ImageDraw.Draw(sh)
(l, t), (r, b) = dot(-12.6, 13.0), dot(12.6, -12.0)
g.rectangle([l, t, r, b], fill=255)
rad = 34 * K; mid = (l + r) / 2; top = b - 2.6 * K
g.ellipse([mid - rad, top, mid + rad, top + 2 * rad], fill=0)
img.paste((12, 40, 196), mask=sh)
c, m = words("ZEISS", SERIF, 23.2 * K, 6.0 * K, (255, 255, 255)); img.paste(c, dot(-11.6, 5.9), m)
c, m = words("T", SANS, 5.4 * K, 7.4 * K, (232, 22, 28)); img.paste(c, dot(-6.6, -18.4), m)
g = ImageDraw.Draw(img); sx, sy = dot(3.4, -22.2)
for k in range(3):
    an = np.pi / 2 + k * np.pi / 3; ux, uy = np.cos(an) * 3.7 * K, np.sin(an) * 3.7 * K
    g.line([sx - ux, sy - uy, sx + ux, sy + uy], fill=(232, 22, 28), width=int(1.15 * K))
img.save(f"{out}/camera.png")

for name, text in [("ring-top", "VARIO-APO-SONNAR"), ("ring-foot", "1.65-2.67 / 14-85 ASPH")]:
    q = Image.new("RGB", (3200, 304), (255, 255, 255))
    c, m = words(text, SANS, 1560, 92, (34, 36, 32), .22); q.paste(c, (820, 106), m); q.save(f"{out}/{name}.png")
