#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Anne Jan Brouwer
# SPDX-License-Identifier: MIT
#
# The app's icons, made by code as the film is: the sun half over the dark curve of a world, the thin
# blue line of its air, a few stars. tools/icon.py [FOLDER] writes icon16.png, icon32.png and icon64.png
# there (metadata/ if no folder is given). Each size is drawn on its own, 8 times as large, and scaled
# down: the small ones get a larger sun and a thicker line of air, so that they still read.
import math, sys
from PIL import Image

def icon(size):
    n = size * 8; img = Image.new("RGB", (n, n)); px = img.load()
    small = size <= 16
    sun_r = (.20 if small else .17) * n; sun_x, sun_y = .5 * n, .60 * n           # the sun stands on the curve
    world_r = 1.15 * n; world_x, world_y = .5 * n, sun_y + world_r                # the world: a large circle, its top at the sun's middle
    air = (.050 if small else .034) * n                                           # how far the air glows above the curve
    stars = [(.14, .13, 1.0), (.80, .10, .8), (.63, .27, .6), (.27, .34, .7), (.90, .38, .5), (.08, .47, .5), (.44, .09, .5)]
    for y in range(n):
        for x in range(n):
            ds = math.hypot(x - sun_x, y - sun_y); dw = math.hypot(x - world_x, y - world_y) - world_r      # dw: above the world's curve when positive
            v = y / n; r, g, b = 4 + 14 * v, 5 + 16 * v, 14 + 44 * v                                # the sky: black to a deep blue
            if not small:
                for sx, sy, k in stars:
                    d = math.hypot(x - sx * n, y - sy * n) / (.012 * n); a = k * max(0.0, 1 - d) ** 2 * 255; r += a; g += a; b += a
            glow = math.exp(-max(0.0, ds - sun_r) / (.075 * n)); wide = .22 * math.exp(-max(0.0, ds - sun_r) / (.30 * n))        # the light around the sun: near and far
            r += 255 * glow + 255 * wide; g += 190 * glow ** 1.4 + 150 * wide; b += 110 * glow ** 2 + 90 * wide
            if ds < sun_r + 1.5: k = min(1.0, (sun_r + 1.5 - ds) / 3); r += (255 - r) * k; g += (246 - g) * k; b += (224 - b) * k   # the sun itself
            near = math.exp(-abs(x - sun_x) / (.34 * n))                                             # the air is lit near the sun
            if dw >= 0: k = math.exp(-dw / air) * (.30 + .70 * near); r += 110 * k; g += 180 * k; b += 255 * k
            else:
                k = min(1.0, -dw / 3)                                                                # the world: dark, a little light on its edge
                e = math.exp(dw / (air * .8)) * near
                r += (6 + 60 * e - r) * k; g += (8 + 70 * e - g) * k; b += (16 + 110 * e - b) * k
            px[x, y] = (min(255, int(r)), min(255, int(g)), min(255, int(b)))
    return img.resize((size, size), Image.LANCZOS)

folder = sys.argv[1] if len(sys.argv) > 1 else "metadata"
for s in (16, 32, 64): icon(s).save(f"{folder}/icon{s}.png", optimize=True)
