#!/usr/bin/env python3
"""Draws Harbor's wallpapers: make.py OUT [NAME...] [--scale S]. Needs numpy, scipy, numba and Pillow. The results are kept in ../files, so this only has to run
again when a picture is to look different. For every wallpaper OUT/NAME/ gets

  still.jpg     the still version, for an iPhone 16's screen (1179 x 2556)
  small.jpg     the same, small, for the picker
  ground.jpg    the live version's background, a third of the size: it has no fine detail
  1.webp ..     the live version's layers from the lowest up, only as large as what is on them
  gust.png      sand only: how far the wind has each layer (red, green, blue), 74 x 160
  about.json    where all that belongs (places in units of the screen's width), and the grains that fly: x, y, gust, layer, red, green, blue in one line"""
import json
import os
import sys

import numpy as np
from PIL import Image
from scipy.ndimage import gaussian_filter

import glass
import sand
from common import MARGIN, MARGIN_GLASS, W, show


def bytes_of(colour, rng):
    return np.clip(show(colour) * 255 + rng.random(colour.shape[:2] + (1,)) , 0, 255).astype(np.uint8)


def main(out, names, scale):
    for name in names:
        rng = np.random.default_rng(5)
        kind = glass.KINDS.get(name) or sand.KINDS[name]
        is_glass = name in glass.KINDS
        to = os.path.join(out, name)
        os.makedirs(to, exist_ok=True)
        ground, layers = (glass if is_glass else sand).draw(name, scale)
        m, w = round((MARGIN_GLASS if is_glass else MARGIN) * scale), round(W * scale)
        about = {"kind": "glass" if is_glass else "sand", "layers": []}
        whole, gusts, grains = ground, [], []
        for i, (col, cover, *gust) in enumerate(layers):
            inner = (slice(m, -m), slice(m, -m))
            a = cover[inner][..., None]
            whole = whole * (1 - a) + col[inner] * a
            rows, cols = np.where((cover > .004).any(1))[0], np.where((cover > .004).any(0))[0]
            free = 10                                   # empty points around, or the edge would be drawn on and on outside
            y0, y1, x0, x1 = max(rows[0] - free, 0), min(rows[-1] + free, cover.shape[0]), max(cols[0] - free, 0), min(cols[-1] + free, cover.shape[1])
            # colour where there is hardly any cover would show at the edges when the layer is scaled: take it from near by
            soft, near = gaussian_filter(col * cover[..., None], (2, 2, 0)), gaussian_filter(cover, 2)[..., None]
            fill = np.where(cover[..., None] > .02, col, soft / np.maximum(near, 1e-4))
            rgba = np.dstack([bytes_of(fill, rng), np.clip(cover * 255 + .5, 0, 255).astype(np.uint8)])[y0:y1, x0:x1]
            Image.fromarray(rgba).save(f"{to}/{i + 1}.webp", quality=88, alpha_quality=90, method=6, exact=True)
            about["layers"].append([round(float(v), 5) for v in ((x0 - m) / w, (y0 - m) / w, (x1 - m) / w, (y1 - m) / w)])
            if gust:
                g, c = gust[0][inner] * cover[inner], cover[inner]
                g, c = gaussian_filter(g, 22 * scale), gaussian_filter(c, 22 * scale)
                gusts.append(np.array(Image.fromarray((g / np.maximum(c, 1e-3)).astype(np.float32)).resize((74, 160), Image.BILINEAR)))
                ys, xs = np.where(cover[inner] > .75)
                k = gust[0][inner][ys, xs]
                pick = rng.choice(len(xs), 700, p=(.12 + k) / (.12 + k).sum())
                for q in pick:
                    y, x = ys[q], xs[q]
                    grains += [round(x / w, 3), round(y / w, 3), round(float(k[q]), 2), i, *(int(v) for v in show(col[inner][y, x]) * 255)]
        if is_glass:
            about["discs"] = [[d["x"], d["y"], d["r"]] for d in kind["discs"]]
        else:
            about["wind"] = [round(float(np.mean([r["wind"][j] for r in kind["rings"]])), 3) for j in (0, 1)]
            about["grains"] = grains
            Image.fromarray(np.clip(np.dstack(gusts) * 255, 0, 255).astype(np.uint8)).save(f"{to}/gust.png")
        still = Image.fromarray(bytes_of(whole, rng))
        still.save(f"{to}/still.jpg", quality=94, subsampling=0)
        still.resize((236, 512), Image.LANCZOS).save(f"{to}/small.jpg", quality=88)
        Image.fromarray(bytes_of(ground, rng)).resize((393, 852), Image.LANCZOS).save(f"{to}/ground.jpg", quality=95, subsampling=0)
        with open(f"{to}/about.json", "w") as f:
            json.dump(about, f, separators=(",", ":"))
        print(name, {f: os.path.getsize(f"{to}/{f}") >> 10 for f in sorted(os.listdir(to))})


if __name__ == "__main__":
    args = sys.argv[1:]
    s = float(args.pop(args.index("--scale") + 1)) if "--scale" in args else 1.
    args = [a for a in args if a != "--scale"]
    if not args:
        raise SystemExit(__doc__)
    main(args[0], args[1:] or [*glass.KINDS, *sand.KINDS], s)
