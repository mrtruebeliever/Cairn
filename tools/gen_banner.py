#!/usr/bin/env python3
"""Generates Cairn's appstore art as pixel art: the banner with the app's own
stones (gen_stones.py) and moonlit shore, the icons with simpler ones that still
read when small. Drawn on a small canvas and scaled up with NEAREST so it stays
crisp.

Output:
  store/banner-720x320.png   360x160 canvas, x2
  store/icon-80.png          40x40 canvas, x2
  store/icon-144.png         36x36 canvas, x4

Run from the project root (needs Pillow):  python3 tools/gen_banner.py
"""
import math
import os

from PIL import Image, ImageChops, ImageDraw, ImageFont

import gen_stones

W, H = 180, 80
SCALE = 4
FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"

# Pebble palette colours, as the app uses them (config.h).
C = {
    "K": (0x00, 0x00, 0x00), "W": (0xFF, 0xFF, 0xFF),
    "L": (0xAA, 0xAA, 0xAA), "D": (0x55, 0x55, 0x55),
    "o": (0x00, 0x00, 0x55),                            # OxfordBlue: dark stone shadow
    "i": (0xFF, 0xFF, 0x55), "A": (0xAA, 0xAA, 0x55),   # Icterine, Brass
    "a": (0x55, 0x55, 0x00),                            # ArmyGreen
    "C": (0xAA, 0xFF, 0xFF),                            # Celeste: foam, glints
    "T": (0x00, 0xAA, 0xAA),                            # TiffanyBlue: sunlit water
    "g": (0x00, 0x55, 0x55),                            # MidnightGreen: deep water
    "G": (0x55, 0xAA, 0xAA),                            # CadetBlue: wet stone
}

def put(img, x, y, c):
    if 0 <= x < img.width and 0 <= y < img.height:
        img.putpixel((x, y), C[c])


def row(img, x0, x1, y, c):
    for x in range(x0, x1 + 1):
        put(img, x, y, c)


# Stones as in art.c: an inset table per row, outline, highlight upper left,
# shadow growing from the lower right, a speck of grit.
STONE_IN = [3, 1, 0, 0, 0, 0, 1, 2]
SH = len(STONE_IN)
INK = {
    "light": ("W", "L", "D", "K"),
    "dark": ("L", "D", "o", "K"),
    "glow": ("W", "i", "A", "K"),
    "wet": ("G", "G", "T", "g"),
}


def inset(i, r, right, tbl=STONE_IN):
    sh = len(tbl)
    v = sh if r < 0 or r >= sh else tbl[r]
    lean = ((i * 5 + 2) % 3 == 0) == right
    if lean and r <= 1:
        v += 2 - r
    elif lean and r >= sh - 2:
        v += r - (sh - 3)
    return v


def stone(img, x, y, w, i, ink, flip=False, every_other=False, tbl=STONE_IN):
    hi, base, shade, outline = INK[ink]
    SH = len(tbl)
    inset_ = lambda ii, r, right: inset(ii, r, right, tbl)
    rr_ = range(SH)
    for r in rr_:
        yy = y + (SH - 1 - r if flip else r)
        if every_other and r % 2:
            continue
        l, rt = x + inset_(i, r, False), x + w - 1 - inset_(i, r, True)
        row(img, l, rt, yy, outline)
        if r in (0, SH - 1):
            continue
        il = x + 1 + max(inset_(i, r - 1, False), inset_(i, r, False), inset_(i, r + 1, False))
        ir = x + w - 2 - max(inset_(i, r - 1, True), inset_(i, r, True), inset_(i, r + 1, True))
        if ir < il:
            continue
        span = ir - il + 1
        if r >= SH - 3:
            frm = il + span * (SH - 2 - r) // 3
            row(img, il, frm - 1, yy, base)
            row(img, frm, ir, yy, shade)
        elif r == 1:
            hw = span * 2 // 3
            row(img, il, il + hw - 1, yy, hi)
            row(img, il + hw, ir, yy, base)
        else:
            row(img, il, ir, yy, base)
            if r == 3 and span > 8:
                put(img, il + 3 + (i * 7) % (span - 6), yy, shade)


def text(img, xy, s, size, fill, shade=None, shadow=(0x00, 0x55, 0x55)):
    """Thresholded bold text with a black outline and a drop shadow."""
    f = ImageFont.truetype(FONT, size)
    mask = Image.new("L", img.size, 0)
    ImageDraw.Draw(mask).text(xy, s, font=f, fill=255)
    mp = mask.point(lambda v: 255 if v > 127 else 0).load()
    ink, outline = {}, set()
    for y in range(img.height):
        for x in range(img.width):
            if mp[x, y]:
                ink[(x, y)] = shade if shade and y > xy[1] + size * 0.55 else fill
                for dx in (-1, 0, 1):
                    for dy in (-1, 0, 1):
                        outline.add((x + dx, y + dy))
    for (x, y) in outline:
        if 0 <= x + 1 < img.width and 0 <= y + 2 < img.height:
            img.putpixel((x + 1, y + 2), shadow)
    for (x, y) in outline:
        put(img, x, y, "K")
    for (x, y), c in ink.items():
        put(img, x, y, c)


# ---------------------------------------------------------------------------
# The banner: the home screen's moonlit shore (src/c/scene.c), wide.
# ---------------------------------------------------------------------------
BW, BH, BSCALE = 360, 160, 2
SHORE = 118
CAIRN_X, MOON = 284, (229, 32)
RGB = [((c >> 16) & 255, (c >> 8) & 255, c & 255) for _, c in gen_stones.PALETTE]
P = gen_stones.P
BAYER = gen_stones.BAYER


def ridge(x, seed, height):
    turn = 2 * math.pi / 65536
    v = (math.sin((x * 260 + seed * 9000) * turn) * 5 + math.sin((x * 710 + seed * 21000) * turn) * 3
         + math.sin((x * 1730 + seed * 5000) * turn))
    return height + int(v * height / 14)


def still_picture():
    """The scene above the water, as palette numbers."""
    sky = ("NIGHT", "NAVY", "NAVY", "COBALT", "COBALT")
    pic = [[P["NIGHT"]] * BW for _ in range(BH)]
    for x in range(BW):
        far, near = SHORE - ridge(x, 1, 46), SHORE - ridge(x, 4, 25)
        for y in range(SHORE):
            odd = (x ^ y) & 1
            if y >= near:
                c = "PINE" if y < near + 5 or (y < near + 11 and odd) else "NAVY"
            elif y >= far:
                c = "DUSK" if y < far + 2 or (y < far + 7 and odd) else "COBALT"
            else:
                t = y * 48 // SHORE
                c = sky[t // 16 + (t % 16 > BAYER[y & 3][x & 3])]
            pic[y][x] = P[c]
    r, haze, (mx, my) = 13, 7, MOON
    for y in range(-r - haze, r + haze + 1):
        for x in range(-r - haze, r + haze + 1):
            d = x * x + y * y
            if d <= r * r:
                crater = ((x - 4) ** 2 + (y + 4) ** 2 <= 10 or (x + 5) ** 2 + (y - 4) ** 2 <= 6
                          or (x - 4) ** 2 + (y - 7) ** 2 <= 4)
                c = "SAND" if crater else "WHITE" if (x + 3) ** 2 + (y + 3) ** 2 <= r * r / 3 else "PALE"
                pic[my + y][mx + x] = P[c]
            elif (d - r * r) * 16 // ((r + haze) ** 2 - r * r) < 13 - BAYER[(my + y) & 3][(mx + x) & 3]:
                pic[my + y][mx + x] = P["COBALT"]
    bottom = SHORE + 3
    for n, (w, h, rock, lean, extra) in enumerate(gen_stones.STONES):
        for y, line in enumerate(gen_stones.stone(n, w, h, rock, extra)):
            for x, c in enumerate(line):
                if c:
                    pic[bottom - h + y][CAIRN_X - w // 2 + lean + x] = c
        bottom -= h - 3
    return pic


def wet(c, y):
    """A colour mirrored in the water, darker and bluer the nearer it comes."""
    r, g, b = RGB[c]
    keep = max(0.0, 0.62 - y * 0.013)
    return tuple(int(v * keep + w * (1 - keep)) for v, w in zip((r, g, b), (0, 0x22, 0x55)))


def snap(rgb, x, y):
    """To the watch's 64 colours, dithered."""
    t = (BAYER[y & 3][x & 3] + 0.5) / 16
    return tuple(min(3, int(v / 85 + t * 0.98)) * 85 for v in rgb)


def banner():
    pic = still_picture()
    img = Image.new("RGB", (BW, BH))
    water = SHORE + 5
    for y in range(water):
        for x in range(BW):
            img.putpixel((x, y), RGB[pic[y][x]])
    half = 96
    for y in range(SHORE, water + 2):
        for x in range(BW):
            if pic[y][x] == P["NIGHT"]:
                img.putpixel((x, y), RGB[P["NAVY"]])
        for x in range(CAIRN_X - half, min(BW, CAIRN_X + half)):
            edge = half - abs(x - CAIRN_X)
            if pic[y][x] == P["NIGHT"] and not (edge < 16 and edge < BAYER[y & 3][x & 3]):
                k = y - SHORE
                img.putpixel((x, y), (255, 255, 170) if k == 0 else (170, 170, 85) if k < 3 else (85, 85, 0))
    for y in range(water + 2, BH):
        d = y - water
        shift = int(math.sin(y * 0.5) * (d + 10) / 14)
        for x in range(BW):
            img.putpixel((x, y), snap(wet(pic[max(0, SHORE - d * 5 // 4)][min(BW - 1, max(0, x + shift))], d), x, y))
    d = ImageDraw.Draw(img)
    # The moon's road, and stray glints beside it.
    for i in range(12):
        y, w = water + 5 + i * 3, 9 + (i * 7) % 8
        d.line([(MOON[0] - w // 2 + (i * 5) % 5 - 2, y), (MOON[0] + w // 2, y)],
               fill=(255, 255, 170) if i < 4 else (170, 170, 170) if i < 8 else (85, 85, 170))
        x = (i * 89 + 30) % BW
        d.line([(x, y + 1), (x + 5 + i % 4, y + 1)], fill=(85, 170, 170) if i < 5 else (0, 85, 170))
    for x in range(0, BW, 2):
        y = water + 1 + round(math.sin(x * 0.04) * 1.5 + math.sin(x * 0.144))
        d.line([(x, y), (x + 1, y)], fill=(170, 255, 255))
        if x % 6 < 3:
            d.line([(x, y + 1), (x + 1, y + 1)], fill=(85, 170, 170))
    for i in range(46):
        x, y = (i * 83 + 17) % BW, 4 + (i * 47) % 66
        if pic[y][x] not in (P["NIGHT"], P["NAVY"]) or (x < 186 and 10 < y < 92):
            continue
        img.putpixel((x, y), (255, 255, 255) if i % 5 == 0 else (170, 170, 170) if i % 3 else (85, 85, 85))

    # The words, on the small canvas so their pixels are twice as large.
    words = Image.new("RGB", (W, H), (255, 0, 255))
    text(words, (6, 5), "CAIRN", 28, "C", "T")
    big = words.resize((BW, BH), Image.NEAREST)
    blank = Image.new("RGB", big.size, (255, 0, 255))
    img.paste(big, (0, 0), ImageChops.difference(big, blank).convert("L").point(lambda v: 255 if v else 0))
    text(img, (16, 78), "Breathe with the tide.", 13, "W", shadow=(0, 0, 0))
    return img


ICON_IN = [3, 1, 0, 0, 0, 0, 1, 3]  # eight rows per stone, so each reads as a pebble


def icon(n):
    """The store icon: a night sky, the cairn, a strip of tide at its foot."""
    img = Image.new("RGB", (n, n))
    for y in range(n):
        row(img, 0, n - 1, y, "K")
    k = n / 36.0
    for x, y, c in ((4, 5, "L"), (31, 4, "W"), (32, 14, "D"), (3, 17, "D")):
        put(img, round(x * k), round(y * k), c)

    surface = round(29 * k)
    sand = surface - 1
    row(img, 0, n - 1, sand, "A")
    cx = n // 2
    widths = [round(w * k) for w in (26, 22, 18, 14)]
    inks = ["light", "dark", "light", "glow"]
    jitter = [0, 1, -1, 0]
    # Each stone rests on the one below: their outlines share two rows.
    pitch = len(ICON_IN) - 2
    for i, (w, ink) in enumerate(zip(widths, inks)):
        y = sand - 1 - i * pitch - (len(ICON_IN) - 1)
        stone(img, cx - w // 2 + jitter[i], y, w, i, ink, tbl=ICON_IN)

    seam = surface + max(3, round(4 * k))
    for x in range(n):
        wy = surface + round(math.sin(x * 2 * math.pi / (12 * k)) * 0.8 * k)
        for y in range(wy, n):
            put(img, x, y, "T" if y < seam else "g")
    for x, dy, w in ((3, 2, 3), (n - 10, 3, 3), (n // 2 - 3, 1, 2)):
        row(img, round(x * k), round(x * k) + round(w * k) - 1, surface + dy, "C")
    prev = surface
    for x in range(n):
        wy = surface + round(math.sin(x * 2 * math.pi / (12 * k)) * 0.8 * k)
        for y in range(min(wy, prev) - 1, max(wy, prev)):
            put(img, x, y, "C")
        prev = wy
    return img


def main():
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    store = os.path.join(root, "store")
    out = os.path.join(store, "banner-720x320.png")
    banner().resize((BW * BSCALE, BH * BSCALE), Image.NEAREST).save(out)
    print("wrote", out)
    icon(40).resize((80, 80), Image.NEAREST).save(os.path.join(store, "icon-80.png"))
    icon(36).resize((144, 144), Image.NEAREST).save(os.path.join(store, "icon-144.png"))
    print("wrote store/icon-80.png, store/icon-144.png")


if __name__ == "__main__":
    main()
