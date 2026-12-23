#!/usr/bin/env python3
"""Generates Cairn's launcher menu icon: four round pebbles stacked on the
shore, under a crescent moon.

The launcher draws menu icons in four greys, and in Dark Mode as their negative
(black and white swap, the two greys swap). So the icon is a line drawing:
black outlines, pebbles in turn dark grey and open (transparent), and no
highlights or shadows, which would swap places.

Output:
  resources/images/menu_icon.png   25x25 on transparent

Run from the project root (needs Pillow):  python3 tools/gen_icon.py
"""
import os

from PIL import Image

N = 25
K, D, OPEN = (0, 0, 0, 255), (85, 85, 85, 255), (0, 0, 0, 0)

# left x, top y, width, height, fill; the bottom pebble first. Each rests on the
# outline of the one below.
PEBBLES = [
    (1, 16, 21, 8, D),
    (4, 11, 17, 6, OPEN),
    (5, 6, 12, 6, D),
    (8, 2, 8, 5, OPEN),
]
CORNER = {8: [5, 3, 1, 0, 0, 1, 2, 4], 6: [3, 1, 0, 0, 1, 3], 5: [2, 1, 0, 1, 2]}   # inset per row
MOON = [
    "..##...",
    "...##..",
    "...###.",
    "...###.",
    "#.####.",
    "#####..",
    ".###...",
]
MOON_AT = (18, 0)


def pebble(x0, y0, w, h):
    return {(x, y0 + r) for r, i in enumerate(CORNER[h]) for x in range(x0 + i, x0 + w - i)}


def art():
    im = Image.new("RGBA", (N, N), OPEN)
    for x0, y0, w, h, fill in PEBBLES:
        o = pebble(x0, y0, w, h)
        for x, y in o:
            inside = all((x + a, y + b) in o for a, b in ((1, 0), (-1, 0), (0, 1), (0, -1)))
            im.putpixel((x, y), fill if inside else K)
    for y, row in enumerate(MOON):
        for x, c in enumerate(row):
            if c == "#":
                im.putpixel((MOON_AT[0] + x, MOON_AT[1] + y), K)
    for x in range(N):
        im.putpixel((x, 23), K)
    return im


def main():
    os.makedirs("resources/images", exist_ok=True)
    art().save("resources/images/menu_icon.png")
    print("wrote resources/images/menu_icon.png (25x25)")


if __name__ == "__main__":
    main()
