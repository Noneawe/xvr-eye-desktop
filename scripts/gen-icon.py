#!/usr/bin/env python3
"""Draws the application icon (same motif as the Android app: camera lens over a recording timeline) and writes
assets/icon.svg, assets/icon-<size>.png (hicolor sizes) and assets/icon.ico (Windows, 16-256 px)."""
import os
from PIL import Image, ImageDraw
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets"); os.makedirs(root, exist_ok=True)
K = 1.3                                   # the Android foreground is drawn for a safe zone; here it fills a rounded square
def T(v, c=54): return (v - c) * K + c    # 108-unit grid -> scaled about the centre

def render(size):
    S = 4; N = size * S; u = N / 108.0
    im = Image.new("RGBA", (N, N), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    # background: rounded square with a soft vertical gradient
    grad = Image.new("RGBA", (N, N)); gd = ImageDraw.Draw(grad)
    for y in range(N):
        t = y / N; c = tuple(int(a + (b - a) * t) for a, b in zip((0x1D, 0x25, 0x33), (0x0D, 0x11, 0x16))); gd.line([(0, y), (N, y)], fill=c + (255,))
    mask = Image.new("L", (N, N), 0); ImageDraw.Draw(mask).rounded_rectangle([0, 0, N - 1, N - 1], radius=int(N * 0.225), fill=255)
    im.paste(grad, (0, 0), mask)
    def circ(cx, cy, r, fill):
        d.ellipse([(cx - r) * u, (cy - r) * u, (cx + r) * u, (cy + r) * u], fill=fill)
    cx, cy = 54, T(44)
    circ(cx, cy, 22 * K, (0xD0, 0xBC, 0xFF, 255)); circ(cx, cy, 15 * K, (0x16, 0x1B, 0x24, 255))        # lens ring
    circ(cx, cy, 8 * K, (0x9A, 0x82, 0xDB, 255)); circ(T(49), T(41 - 0), 2.6 * K, (255, 255, 255, 255))   # iris, highlight
    # timeline: recorded track with a recorded part and one motion segment
    y0, y1 = T(76), T(80); x0, x1 = T(28), T(80); r = (y1 - y0) / 2
    d.rounded_rectangle([x0 * u, y0 * u, x1 * u, y1 * u], radius=r * u, fill=(0x62, 0x5B, 0x71, 255))
    d.rounded_rectangle([x0 * u, y0 * u, T(50) * u, y1 * u], radius=r * u, fill=(0xD0, 0xBC, 0xFF, 255))
    d.rectangle([T(54) * u, T(75) * u, T(65) * u, T(81) * u], fill=(0xFF, 0xB7, 0x4D, 255))
    return im.resize((size, size), Image.LANCZOS)

sizes = [16, 24, 32, 48, 64, 128, 256, 512]
for s in sizes: render(s).save(os.path.join(root, "icon-%d.png" % s))
render(256).save(os.path.join(root, "icon.ico"), sizes=[(s, s) for s in (16, 24, 32, 48, 64, 128, 256)])
c = lambda v: round(T(v), 2)
svg = f'''<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 108 108" width="256" height="256">
  <defs><linearGradient id="g" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#1D2533"/><stop offset="1" stop-color="#0D1116"/></linearGradient></defs>
  <rect width="108" height="108" rx="24.3" fill="url(#g)"/>
  <circle cx="54" cy="{c(44)}" r="{round(22*K,2)}" fill="#D0BCFF"/><circle cx="54" cy="{c(44)}" r="{round(15*K,2)}" fill="#161B24"/>
  <circle cx="54" cy="{c(44)}" r="{round(8*K,2)}" fill="#9A82DB"/><circle cx="{c(49)}" cy="{c(41)}" r="{round(2.6*K,2)}" fill="#fff"/>
  <rect x="{c(28)}" y="{c(76)}" width="{round(T(80)-T(28),2)}" height="{round(T(80)-T(76),2)}" rx="{round((T(80)-T(76))/2,2)}" fill="#625B71"/>
  <path d="M{c(28)+2.6},{c(76)}h{round(T(50)-T(28)-2.6,2)}v{round(T(80)-T(76),2)}h-{round(T(50)-T(28)-2.6,2)}a2.6,2.6 0 0 1 -2.6,-2.6v-{round(T(80)-T(76)-5.2,2)}a2.6,2.6 0 0 1 2.6,-2.6z" fill="#D0BCFF"/>
  <rect x="{c(54)}" y="{c(75)}" width="{round(T(65)-T(54),2)}" height="{round(T(81)-T(75),2)}" fill="#FFB74D"/>
</svg>
'''
open(os.path.join(root, "icon.svg"), "w").write(svg)
print("ok")
