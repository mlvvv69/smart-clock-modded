#!/usr/bin/env python3
# Draws the project logo (docs/logo/): a Liquid Glass clock over neon ribbons, as on the
# clock face. Usage: python3 tools/mklogo.py docs/logo   (needs Pillow)
import math, sys
from PIL import Image, ImageDraw, ImageFilter, ImageChops

out = sys.argv[1]
S = 2048                      # drawn at 2x, saved at 1024, 512, 256
cx = cy = S / 2

def lerp(a, b, t): return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))

# 1. background: deep indigo to violet, diagonal
bg = Image.new('RGB', (S, S))
px = bg.load()
c0, c1, c2 = (14, 5, 38), (44, 16, 112), (104, 44, 230)
for y in range(S):
    for x in range(0, S):
        t = (x * 0.45 + y * 0.55) / S
        px[x, y] = lerp(c0, c1, t / 0.6) if t < 0.6 else lerp(c1, c2, (t - 0.6) / 0.4)

# 2. neon ribbons, like the clock's wallpaper: bright cores with a glow
neon = Image.new('RGB', (S, S), (0, 0, 0))
d = ImageDraw.Draw(neon)
def ribbon(y0, amp, per, ph, w, col):
    pts = [(x, y0 + amp * math.sin(x / per + ph) + 0.08 * amp * math.sin(x / (per / 3.1) + ph * 2))
           for x in range(-40, S + 41, 8)]
    d.line(pts, fill=col, width=w, joint='curve')
for y0, amp, per, ph in [(380, 160, 330, 0.3), (760, 210, 420, 2.0), (1300, 190, 380, 4.1),
                         (1700, 150, 300, 1.2)]:
    ribbon(y0, amp, per, ph, 26, (150, 80, 255))
glow = neon.filter(ImageFilter.GaussianBlur(46))
core = Image.new('RGB', (S, S), (0, 0, 0))
d = ImageDraw.Draw(core)
for y0, amp, per, ph in [(380, 160, 330, 0.3), (760, 210, 420, 2.0), (1300, 190, 380, 4.1),
                         (1700, 150, 300, 1.2)]:
    pts = [(x, y0 + amp * math.sin(x / per + ph) + 0.08 * amp * math.sin(x / (per / 3.1) + ph * 2))
           for x in range(-40, S + 41, 8)]
    d.line(pts, fill=(235, 215, 255), width=7, joint='curve')
core = core.filter(ImageFilter.GaussianBlur(2))
scene = ImageChops.add(ImageChops.add(bg, glow), ImageChops.multiply(neon.filter(ImageFilter.GaussianBlur(8)), Image.new('RGB', (S, S), (200, 200, 200))))
scene = ImageChops.screen(scene, core)

# 3. the glass disc: a shadow, the scene blurred behind, a white tint, a lens rim, a highlight
R = int(S * 0.31)
box = (cx - R, cy - R, cx + R, cy + R)
shadow = Image.new('L', (S, S), 0)
ImageDraw.Draw(shadow).ellipse((cx - R, cy - R + 40, cx + R, cy + R + 40), fill=150)
shadow = shadow.filter(ImageFilter.GaussianBlur(60))
scene = Image.composite(Image.new('RGB', (S, S), (6, 2, 18)), scene, shadow)

frost = scene.filter(ImageFilter.GaussianBlur(38))
# the lens: towards the rim, what's behind is magnified (sampled further in)
lens = frost.copy()
lp, fp = lens.load(), frost.load()
sharp = scene.load()
band = R * 0.20
for y in range(int(cy - R), int(cy + R) + 1):
    for x in range(int(cx - R), int(cx + R) + 1):
        dx, dy = x - cx, y - cy
        r = math.hypot(dx, dy)
        if r > R or r < R - band:
            continue
        u = 1 - (R - r) / band                        # 1 at the rim
        m = band * 0.65 * u * u
        k = (r - m) / r
        sx, sy = int(cx + dx * k), int(cy + dy * k)
        sr = sharp[int(cx + dx * (r - m * 1.18) / r), int(cy + dy * (r - m * 1.18) / r)]
        sg = sharp[sx, sy]
        sb = sharp[int(cx + dx * (r - m * 0.82) / r), int(cy + dy * (r - m * 0.82) / r)]
        f = fp[x, y]
        w = (u ** 1.6) * 0.85
        lp[x, y] = tuple(int(f[i] * (1 - w) + (sr, sg, sb)[i][i] * w) for i in range(3))
glass = lens
# white tint: 22% at the top to 10% at the bottom
tint = Image.new('RGB', (S, S), (255, 255, 255))
ta = Image.new('L', (S, S), 0)
tp = ta.load()
for y in range(int(cy - R), int(cy + R) + 1):
    a = int(255 * (0.22 - 0.12 * (y - (cy - R)) / (2 * R)))
    for x in range(int(cx - R), int(cx + R) + 1):
        tp[x, y] = a
glass = Image.composite(tint, glass, ta)
disc = Image.new('L', (S, S), 0)
ImageDraw.Draw(disc).ellipse(box, fill=255)
scene = Image.composite(glass, scene, disc)

# rim highlight: bright where it faces the light (top left), faint across
rim = Image.new('L', (S, S), 0)
rp = rim.load()
for y in range(int(cy - R) - 2, int(cy + R) + 3):
    for x in range(int(cx - R) - 2, int(cx + R) + 3):
        dx, dy = x - cx, y - cy
        r = math.hypot(dx, dy)
        t = R - r
        if t < -1.5 or t > 30:
            continue
        nx, ny = dx / (r or 1), dy / (r or 1)
        dot = nx * -0.55 + ny * -0.83
        k = math.exp(-max(t, 0) / 5.5) * (0.85 * dot if dot > 0 else -0.35 * dot) + 0.18 * math.exp(-max(t, 0) / 2)
        if t < 0:
            k *= max(0, 1 + t / 1.5)
        rp[x, y] = max(0, min(255, int(255 * k)))
scene = Image.composite(Image.new('RGB', (S, S), (255, 255, 255)), scene, rim)

# 4. the hands at 10:10, ticks, centre: white, with a soft shadow
hands = Image.new('L', (S, S), 0)
hd = ImageDraw.Draw(hands)
def hand(angle, length, width):
    a = math.radians(angle)
    x2, y2 = cx + length * math.sin(a), cy - length * math.cos(a)
    xb, yb = cx - 0.12 * length * math.sin(a), cy + 0.12 * length * math.cos(a)
    hd.line((xb, yb, x2, y2), fill=255, width=width)
    for (px_, py_) in ((xb, yb), (x2, y2)):
        hd.ellipse((px_ - width / 2, py_ - width / 2, px_ + width / 2, py_ + width / 2), fill=255)
hand(305, R * 0.48, 46)
hand(60, R * 0.70, 32)
hd.ellipse((cx - 34, cy - 34, cx + 34, cy + 34), fill=255)
for i in range(12):
    a = math.radians(i * 30)
    r1, r2 = R * (0.80 if i % 3 else 0.74), R * 0.86
    w = 18 if i % 3 == 0 else 10
    hd.line((cx + r1 * math.sin(a), cy - r1 * math.cos(a), cx + r2 * math.sin(a), cy - r2 * math.cos(a)),
            fill=255 if i % 3 == 0 else 150, width=w)
hshadow = hands.filter(ImageFilter.GaussianBlur(18)).point(lambda v: v * 0.45)
hshadow = ImageChops.offset(hshadow, 0, 14)
scene = Image.composite(Image.new('RGB', (S, S), (10, 4, 30)), scene, hshadow)
scene = Image.composite(Image.new('RGB', (S, S), (255, 255, 255)), scene, hands)

# 5. the app-icon shape: a rounded square
mask = Image.new('L', (S, S), 0)
ImageDraw.Draw(mask).rounded_rectangle((0, 0, S - 1, S - 1), radius=int(S * 0.225), fill=255)
logo = scene.convert('RGBA')
logo.putalpha(mask)
for n in (512, 256):
    logo.resize((n, n), Image.LANCZOS).save(f'{out}/logo-{n}.png', optimize=True)
logo.resize((1024, 1024), Image.LANCZOS).save(f'{out}/logo.png', optimize=True)
print('ok')
