#!/usr/bin/env python3
"""Generates the cairn's stones and the palette its scenery is drawn with.

Nine pebbles, bottom to top, each with its own shape and kind of rock. A stone
is a bumpy squashed ellipse lit from the upper left -- where the moon hangs --
and reduced to a handful of tones with an ordered dither, so it stays pixel art
at the watch's 64 colours.

  resources/stones.raw   4 bits a pixel, left pixel in the high nibble, stones
                         one after the other
  src/c/stones.h         the palette and, per stone, size, offset and lean

Everything in the scene shares one 16-colour palette, so the watch can keep the
whole picture at 4 bits a pixel and recolour it (under water, mirrored) by
looking up 16 entries instead of touching pixels one by one.

    python3 tools/gen_stones.py [--preview FILE]
"""
import argparse
import math
import os
import random

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

PALETTE = [
    ("CLEAR", 0x000000), ("NIGHT", 0x000000), ("NAVY", 0x000055), ("COBALT", 0x0055AA),
    ("PINE", 0x005555), ("DUSK", 0x5555AA), ("WHITE", 0xFFFFFF), ("GREY", 0xAAAAAA),
    ("DARK", 0x555555), ("SAND", 0xAAAA55), ("PALE", 0xFFFFAA), ("OLIVE", 0x555500),
    ("ROSE", 0xAA5555), ("MOSS", 0x55AA55), ("LILAC", 0xAAAAFF), ("GOLD", 0xFFFF55),
]
P = {n: i for i, (n, _) in enumerate(PALETTE)}

# Tones from shadow to highlight.
ROCK = {
    "granite": ("NIGHT", "DARK", "GREY", "GREY", "WHITE"),
    "slate": ("NAVY", "DARK", "DUSK", "LILAC", "WHITE"),
    "sandstone": ("OLIVE", "OLIVE", "SAND", "SAND", "PALE"),
    "porphyry": ("NAVY", "DARK", "ROSE", "ROSE", "PALE"),
    "chalk": ("DARK", "GREY", "GREY", "WHITE", "WHITE"),
    "basalt": ("NIGHT", "NAVY", "DARK", "DARK", "GREY"),
}
#        width height rock        lean  extras
STONES = [
    (80, 20, "granite", 0, "moss"),
    (66, 17, "basalt", 3, "vein"),
    (60, 15, "sandstone", -3, "strata"),
    (48, 14, "slate", 2, ""),
    (44, 13, "granite", -2, "speck"),
    (36, 12, "porphyry", 2, "speck"),
    (30, 11, "chalk", -1, ""),
    (24, 10, "slate", 1, "vein"),
    (18, 10, "sandstone", 0, ""),
]
BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]


def stone(n, w, h, rock, extra):
    rnd = random.Random(40 + n)
    waves = [(k, rnd.uniform(0, 2 * math.pi), rnd.uniform(0.02, 0.06)) for k in (2, 3, 5)]
    cx, cy = (w - 1) / 2, (h - 1) / 2

    def radius(x, y):
        u, v = (x - cx) / (w / 2), (y - cy) / (h / 2)
        a = math.atan2(v, u)
        bump = 1 + sum(s * math.sin(k * a + p) for k, p, s in waves) - 0.05
        return (abs(u) ** 2.9 + abs(v) ** 2.3) ** (1 / 2.55) / bump, u, v

    tones = ROCK[rock]
    px = [[0] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            r, u, v = radius(x, y)
            if r > 1:
                continue
            if any(not (0 <= x + dx < w and 0 <= y + dy < h) or radius(x + dx, y + dy)[0] > 1
                   for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))):
                px[y][x] = P["NIGHT"]
                continue
            z = math.sqrt(max(0, 1 - r * r))
            light = -0.36 * u - 0.60 * v + 0.40 * z + 0.27
            if extra == "strata":
                light += 0.13 * math.sin(v * 7 + u * 1.5)
            t = light * 4.2 + (BAYER[y % 4][x % 4] / 16 - 0.5) * 0.55
            px[y][x] = P[tones[max(0, min(4, int(t)))]]
            # Moonlight thrown back by the water along the foot.
            if v > 0.62 and -0.75 < u < 0.55 and (x + y) % 2 == 0 and rock != "sandstone":
                px[y][x] = P["PINE"]
    inside = [(x, y) for y in range(2, h - 2) for x in range(3, w - 3) if radius(x, y)[0] < 0.8]
    if extra == "speck":
        for x, y in rnd.sample(inside, len(inside) // 26):
            px[y][x] = P["DARK"]
    if extra == "vein":
        x, y = w * 0.62, 2.0
        while y < h - 3:
            xi, yi = int(x), int(y)
            if radius(xi, yi)[0] < 0.86:
                px[yi][xi] = P["LILAC" if rock == "basalt" else "WHITE"]
            y += 0.5
            x += rnd.uniform(-0.2, 1.1)
    if extra == "moss":
        for x in range(w):
            depth = 2.6 + 3.2 * abs(math.sin(x * 0.33)) - 5 * max(0, 0.62 - x / w)
            col = [y for y in range(h) if px[y][x]]
            if 0.5 * w < x < 0.93 * w and len(col) > 6:
                for k, y in enumerate(col[1:1 + int(depth)]):
                    px[y][x] = P["MOSS"] if (k < 2 or (x + y) % 2) else P["PINE"]
    return px


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--preview")
    args = ap.parse_args()
    data, rows, sprites = bytearray(), [], []
    for n, (w, h, rock, lean, extra) in enumerate(STONES):
        px = stone(n, w, h, rock, extra)
        sprites.append(px)
        rows.append("  {%d, %d, %d, %d}," % (w, h, lean, len(data)))
        for r in px:
            for x in range(0, w, 2):
                data.append(r[x] << 4 | (r[x + 1] if x + 1 < w else 0))
    with open(os.path.join(ROOT, "resources", "stones.raw"), "wb") as f:
        f.write(data)
    with open(os.path.join(ROOT, "src", "c", "stones.h"), "w") as f:
        f.write("#pragma once\n// Generated by tools/gen_stones.py -- do not edit.\n#include <stdint.h>\n\n")
        f.write("// The scene's palette; CLEAR is a hole in a stone's picture.\nenum {\n")
        f.write("".join("  P_%s,\n" % n for n, _ in PALETTE) + "  P_COUNT\n};\n")
        f.write("#define SCENE_PALETTE { \\\n" + "".join(
            "  0x%02X, /* %s */ \\\n" % (0xC0 | (c >> 22 & 3) << 4 | (c >> 14 & 3) << 2 | (c >> 6 & 3), n)
            for n, c in PALETTE) + "}\n\n")
        f.write("typedef struct {\n  uint8_t w, h;\n  int8_t lean;      // px off the cairn's middle\n"
                "  uint16_t at;      // offset in stones.raw\n} Stone;\n\n")
        f.write("#define NUM_STONES %d\n#define STONES_BYTES %d\nstatic const Stone STONES[NUM_STONES] = {\n%s\n};\n"
                % (len(STONES), len(data), "\n".join(rows)))
    print("stones: %d bytes" % len(data))
    if args.preview:
        from PIL import Image
        im = Image.new("RGB", (120, 112), (0, 0, 60))
        y = 107
        for px, (w, h, _, lean, _) in zip(sprites, STONES):
            y -= h - 3
            for j, r in enumerate(px):
                for i, c in enumerate(r):
                    if c:
                        v = PALETTE[c][1]
                        im.putpixel((60 - w // 2 + lean + i, y + j), (v >> 16, v >> 8 & 255, v & 255))
        im.resize((720, 672), Image.NEAREST).save(args.preview)


if __name__ == "__main__":
    main()
