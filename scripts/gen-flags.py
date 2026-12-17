#!/usr/bin/env python3
"""Draws simple flat flag icons (64x48, rounded corners) for the language list -> assets/flags/<tag>.png.
Drawn instead of using emoji flags because Windows has no colour flag emoji."""
import math, os
from PIL import Image, ImageDraw
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "flags"); os.makedirs(out, exist_ok=True)
W, H, S = 64, 48, 6
def rgb(h): return tuple(int(h[i:i + 2], 16) for i in (1, 3, 5)) + (255,)
def base(): return Image.new("RGBA", (W * S, H * S), (255, 255, 255, 255))
def hbands(cols, ws=None):
    im = base(); d = ImageDraw.Draw(im); ws = ws or [1] * len(cols); t = sum(ws); y = 0
    for c, w in zip(cols, ws): h = H * S * w / t; d.rectangle([0, y, W * S, y + h], fill=rgb(c)); y += h
    return im
def vbands(cols):
    im = base(); d = ImageDraw.Draw(im)
    for i, c in enumerate(cols): d.rectangle([W * S * i / len(cols), 0, W * S * (i + 1) / len(cols), H * S], fill=rgb(c))
    return im
def star(d, cx, cy, r, fill, rot=-90):
    pts = []
    for i in range(10):
        a = math.radians(rot + i * 36); rr = r if i % 2 == 0 else r * 0.382; pts.append((cx + rr * math.cos(a), cy + rr * math.sin(a)))
    d.polygon(pts, fill=fill)
def nordic(bg, cross, inner=None):
    im = base(); d = ImageDraw.Draw(im); d.rectangle([0, 0, W * S, H * S], fill=rgb(bg))
    cx = W * S * 0.36; t = H * S * 0.22
    d.rectangle([cx - t / 2, 0, cx + t / 2, H * S], fill=rgb(cross)); d.rectangle([0, H * S / 2 - t / 2, W * S, H * S / 2 + t / 2], fill=rgb(cross))
    if inner:
        t2 = t * 0.5; d.rectangle([cx - t2 / 2, 0, cx + t2 / 2, H * S], fill=rgb(inner)); d.rectangle([0, H * S / 2 - t2 / 2, W * S, H * S / 2 + t2 / 2], fill=rgb(inner))
    return im
def gb():
    im = base(); d = ImageDraw.Draw(im); w, h = W * S, H * S; d.rectangle([0, 0, w, h], fill=rgb("#012169"))
    def diag(col, t):
        for (x0, y0, x1, y1) in ((0, 0, w, h), (w, 0, 0, h)):
            dx, dy = x1 - x0, y1 - y0; L = math.hypot(dx, dy); nx, ny = -dy / L * t / 2, dx / L * t / 2
            d.polygon([(x0 + nx, y0 + ny), (x1 + nx, y1 + ny), (x1 - nx, y1 - ny), (x0 - nx, y0 - ny)], fill=rgb(col))
    diag("#FFFFFF", h * 0.34); diag("#C8102E", h * 0.14)
    d.rectangle([w / 2 - h * 0.2, 0, w / 2 + h * 0.2, h], fill=rgb("#FFFFFF")); d.rectangle([0, h * 0.5 - h * 0.2, w, h * 0.5 + h * 0.2], fill=rgb("#FFFFFF"))
    d.rectangle([w / 2 - h * 0.12, 0, w / 2 + h * 0.12, h], fill=rgb("#C8102E")); d.rectangle([0, h * 0.5 - h * 0.12, w, h * 0.5 + h * 0.12], fill=rgb("#C8102E"))
    return im
def cn():
    im = base(); d = ImageDraw.Draw(im); d.rectangle([0, 0, W * S, H * S], fill=rgb("#DE2910")); Y = rgb("#FFDE00")
    star(d, 11 * S, 12 * S, 8 * S, Y)
    for (x, y) in ((22, 5), (26, 10), (26, 17), (22, 22)): star(d, x * S, y * S, 2.6 * S, Y, rot=-90)
    return im
def jp():
    im = base(); d = ImageDraw.Draw(im); r = H * S * 0.3; d.ellipse([W * S / 2 - r, H * S / 2 - r, W * S / 2 + r, H * S / 2 + r], fill=rgb("#BC002D")); return im
def pt():
    im = base(); d = ImageDraw.Draw(im); d.rectangle([0, 0, W * S * 0.4, H * S], fill=rgb("#006600")); d.rectangle([W * S * 0.4, 0, W * S, H * S], fill=rgb("#FF0000"))
    cx, cy = W * S * 0.4, H * S / 2; d.ellipse([cx - 8 * S, cy - 8 * S, cx + 8 * S, cy + 8 * S], fill=rgb("#FFDD00")); d.ellipse([cx - 5 * S, cy - 5 * S, cx + 5 * S, cy + 5 * S], fill=rgb("#FF0000")); d.ellipse([cx - 3 * S, cy - 3 * S, cx + 3 * S, cy + 3 * S], fill=rgb("#FFFFFF")); return im
def es(): return hbands(["#AA151B", "#F1BF00", "#AA151B"], [1, 2, 1])
def globe():
    im = Image.new("RGBA", (W * S, H * S), (0, 0, 0, 0)); d = ImageDraw.Draw(im); r = H * S * 0.46; cx, cy = W * S / 2, H * S / 2
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=rgb("#2F6FDE"))
    land = Image.new("RGBA", im.size, (0, 0, 0, 0)); ld = ImageDraw.Draw(land); G = rgb("#4CAF50")
    ld.polygon([(cx - 14 * S, cy - 16 * S), (cx - 2 * S, cy - 18 * S), (cx + 2 * S, cy - 8 * S), (cx - 6 * S, cy - 2 * S), (cx - 16 * S, cy - 6 * S)], fill=G)
    ld.polygon([(cx - 4 * S, cy + 2 * S), (cx + 8 * S, cy + 2 * S), (cx + 4 * S, cy + 16 * S), (cx - 2 * S, cy + 20 * S), (cx - 7 * S, cy + 10 * S)], fill=G)
    ld.polygon([(cx + 10 * S, cy - 14 * S), (cx + 20 * S, cy - 8 * S), (cx + 16 * S, cy + 2 * S), (cx + 10 * S, cy - 4 * S)], fill=G)
    m = Image.new("L", im.size, 0); ImageDraw.Draw(m).ellipse([cx - r, cy - r, cx + r, cy + r], fill=255); im.paste(land, (0, 0), Image.composite(land.getchannel("A"), Image.new("L", im.size, 0), m))
    d.arc([cx - r, cy - r, cx + r, cy + r], 0, 360, fill=rgb("#FFFFFF"), width=S); return im
flags = {
    "en": gb(), "es": es(), "pt": pt(), "fr": vbands(["#0055A4", "#FFFFFF", "#EF4135"]), "de": hbands(["#000000", "#DD0000", "#FFCE00"]),
    "it": vbands(["#009246", "#FFFFFF", "#CE2B37"]), "zh": cn(), "ja": jp(), "pl": hbands(["#FFFFFF", "#DC143C"]), "uk": hbands(["#0057B7", "#FFD700"]),
    "bg": hbands(["#FFFFFF", "#00966E", "#D62612"]), "ro": vbands(["#002B7F", "#FCD116", "#CE1126"]), "fi": nordic("#FFFFFF", "#003580"),
    "sv": nordic("#006AA7", "#FECC00"), "nb": nordic("#BA0C2F", "#FFFFFF", "#00205B"), "globe": globe(),
}
for tag, im in flags.items():
    if tag != "globe":
        mask = Image.new("L", im.size, 0); ImageDraw.Draw(mask).rounded_rectangle([0, 0, W * S - 1, H * S - 1], radius=5 * S, fill=255)
        o = Image.new("RGBA", im.size, (0, 0, 0, 0)); o.paste(im, (0, 0), mask); ImageDraw.Draw(o).rounded_rectangle([0, 0, W * S - 1, H * S - 1], radius=5 * S, outline=(0, 0, 0, 70), width=S); im = o
    im.resize((W, H), Image.LANCZOS).save(os.path.join(out, tag + ".png"))
print("ok", len(flags))
