"""Wallpapers of coloured sand: Rings of sand, still smooth on one side, that a gust tears open and carries off in folds.
Each ring is a sheet of millions of grains: a grain has a place on the ring (angle, radius), the gust moves it the further the later its angle comes, and the sheet's
own slope gives it light and shadow. Drawn by make.py."""
import numpy as np
from numba import njit, prange
from scipy.ndimage import gaussian_filter, shift

from common import H, MARGIN, W, ground_of, noise, rgb

# rings from the lowest up: r0..r1 radii, a0..a1 angles in degrees (0 right, 90 down) from the smooth end to the torn one, tear: the angle where the gust begins,
# wind: where it blows and how far, folds: how deep, colours: shadow, body, light. centre: x, y
KINDS = {
    "drift": dict(
        ground=[(0, "#f0d9c4"), (.35, "#dcb9a6"), (.7, "#a98391"), (1, "#5f4f70")], glow=(.75, .35, .8, "#fff3e0", .55), centre=(.98, 1.30), seed=11,
        rings=[
            dict(r=(.62, .93), a=(40, 262), tear=196, wind=(-.18, -1.0, .52), folds=.9, colours=["#7a6f88", "#d9cdc6", "#fffaf2"]),
            dict(r=(.36, .64), a=(30, 270), tear=188, wind=(-.42, -.95, .60), folds=1.1, colours=["#07424f", "#189a9c", "#a5f0dc"]),
            dict(r=(.10, .40), a=(20, 285), tear=176, wind=(-.80, -.70, .74), folds=1.35, colours=["#7a1d1c", "#ef6a45", "#ffd9a8"]),
        ]),
    "nebula": dict(
        ground=[(0, "#0c0a1e"), (.45, "#1a1440"), (.8, "#2a1a4e"), (1, "#120c28")], glow=(.35, .75, .8, "#4b3aa8", .55), centre=(.10, 1.52), seed=23,
        rings=[
            dict(r=(.66, .98), a=(120, -72), tear=2, wind=(.10, -1.0, .60), folds=1.0, colours=["#1c1a5c", "#4a54d8", "#b9ccff"]),
            dict(r=(.38, .68), a=(125, -80), tear=-4, wind=(.36, -.95, .66), folds=1.15, colours=["#4a0f55", "#c23aa8", "#ffc4ec"]),
            dict(r=(.10, .42), a=(130, -95), tear=4, wind=(.72, -.80, .80), folds=1.35, colours=["#7a3a08", "#f2a63a", "#fff0b8"]),
        ]),
    "monsoon": dict(
        ground=[(0, "#dfe4ee"), (.4, "#b9c4d8"), (.75, "#8494b4"), (1, "#55658c")], glow=(.2, .3, .8, "#ffffff", .5), centre=(.70, -.10), seed=37,
        rings=[
            dict(r=(.98, 1.34), a=(-4, 176), tear=92, wind=(-.25, 1.0, .50), folds=1.0, colours=["#5d6b95", "#c4cde4", "#ffffff"]),
            dict(r=(.64, 1.01), a=(-6, 180), tear=84, wind=(-.42, .95, .74), folds=1.2, colours=["#0d1d6e", "#2f55dc", "#a9cdff"]),
            dict(r=(.28, .68), a=(-10, 186), tear=72, wind=(-.30, 1.0, .98), folds=1.4, colours=["#8a2a05", "#f58a1f", "#ffe3a0"]),
        ]),
}


@njit(cache=True)
def place(u, v, r0, r1, a0, a1, tear, wx, wy, far, folds, cx, cy, s):
    """Where the grain at (u along, v across) lies, and how far the gust has it (0..)."""
    a = a0 + (a1 - a0) * u
    r = r0 + (r1 - r0) * v
    # the brush's edge is never quite even
    r += .012 * noise(a * 1.7, v * 1.5, s) + .004 * noise(a * 5., v * 3., s + 1)
    x, y = r * np.cos(a), r * np.sin(a)
    way = 1. if a1 > a0 else -1.
    late = (a - tear) * way + .32 * noise(v * 1.7 + 3., a * .6, s + 2) + .10 * noise(v * 6., a * 2., s + 3)
    g = max(late, 0.) / max((a1 - tear) * way, .2)
    k = g * g * (3 - 2 * g) if g < 1 else g
    # carried by the wind, with folds that grow on the way
    nx, ny = -wy, wx
    f1 = noise(x * 2.3 + 1.3 * k, y * 2.3, s + 5)
    f2 = noise(x * 4.6 + 5., y * 4.6 - 1.7 * k, s + 6)
    f3 = noise(v * 3.1 + 2., k * 2.4, s + 7)
    f4 = noise(v * 9., k * 5., s + 8)
    along = far * k * (.62 + .75 * v * .6 + .42 * f1 + .16 * f4)
    aside = folds * k * (.20 * f2 + .16 * f3 + .05 * f4) + folds * .10 * k * np.sin(5.2 * v + 3.5 * k + 2. * f1)
    x += wx * along + nx * aside
    y += wy * along + ny * aside
    # the height of the sheet: folds towards the eye
    z = folds * min(k * 1.6, 1.) * (.085 * f2 + .070 * f1 + .055 * np.sin(7. * v + 4.5 * k + 2.4 * f1) + .022 * f4) + .010 * noise(a * 3., v * 4., s + 9)
    return cx + x, cy + y, z, k


@njit(parallel=True, cache=True)
def grains(n, parts, w, h, ring, cx, cy, seed, light, col, cov, top, wind, m):
    """Drops n grains; every part of the ring's length has its own thread and picture."""
    r0, r1, a0, a1, tear, wx, wy, far, folds = ring
    e = 1e-3
    for p in prange(parts):
        np.random.seed(seed * 100 + p)
        for _ in range(n // parts):
            u = np.random.random()
            v = np.random.random()
            x, y, z, k = place(u, v, r0, r1, a0, a1, tear, wx, wy, far, folds, cx, cy, seed)
            if not (-m / w - .02 < x < 1 + m / w + .02 and -m / w - .02 < y < h / w + .02):
                continue
            # thinner where the wind has it, in streaks
            thin = 1.
            if k > 0:
                gap = noise(v * 7. + 9., k * 1.6, seed + 20) * .5 + .5 * noise(v * 21., k * 3., seed + 21)
                thin = 1.15 - k * (.80 + .85 * gap) - .55 * max(k - .62, 0.) / .38
            edge = min(v, 1 - v) * (r1 - r0)
            if np.random.random() > thin or np.random.random() > edge / (.004 + .012 * np.random.random()) + .06:
                continue
            x1, y1, z1, _k = place(u + e, v, r0, r1, a0, a1, tear, wx, wy, far, folds, cx, cy, seed)
            x2, y2, z2, _k = place(u, v + e, r0, r1, a0, a1, tear, wx, wy, far, folds, cx, cy, seed)
            ax, ay, az = x1 - x, y1 - y, z1 - z
            bx, by, bz = x2 - x, y2 - y, z2 - z
            nx, ny, nz = ay * bz - az * by, az * bx - ax * bz, ax * by - ay * bx
            q = np.sqrt(nx * nx + ny * ny + nz * nz) + 1e-12
            if nz < 0:
                q = -q
            nx, ny, nz = nx / q, ny / q, nz / q
            lam = nx * light[0] + ny * light[1] + nz * light[2]
            shine = max(nx * light[3] + ny * light[4] + nz * light[5], 0.) ** 18
            streak = .5 + .5 * noise((r0 + (r1 - r0) * v) * 260., u * 5., seed + 30) * max(1 - 2.5 * k, 0.)
            lit = .20 + .62 * lam + .16 * (streak - .5) + .30 * shine + .62 * (np.random.random() - .5) - .20 * (.5 - v) * max(1 - k, 0.)
            # the finest dust strays
            spread = .0009 + .010 * k * k * np.random.random() ** 6
            x += spread * np.random.normal()
            y += spread * np.random.normal()
            i, j = int(np.floor(x * w)) + m, int(np.floor(y * w)) + m
            if i < 0 or j < 0 or i >= w + 2 * m or j >= h:
                continue
            glint = 1.
            if np.random.random() < .0006 * (1 + 3 * k):
                glint, lit = 5., 1.6
            # nearer grains (higher z) cover the lower ones: weights grow with height
            weight = np.exp(min(z * 34., 6.)) * glint
            t = max(lit, 0.)
            col[p, j, i] += weight * t
            cov[p, j, i] += 1.
            top[p, j, i] += weight
            wind[p, j, i] += min(k, 1.)


def colours(t, names):
    a, b, c = (rgb(n) for n in names)
    lo, hi = np.clip(t / .5, 0, 1)[..., None], np.clip((t - .5) / .6, 0, 1)[..., None]
    lo, hi = lo * lo * (3 - 2 * lo), hi ** 1.5
    return (a * (1 - lo) + b * lo) * (1 - hi) + c * hi


def ring_layer(kind, i, scale, density=9.):
    d = kind["rings"][i]
    m = round(MARGIN * scale)
    w, h = round(W * scale), round(H * scale) + 2 * m
    rad = np.pi / 180
    a0, a1, tear = d["a"][0] * rad, d["a"][1] * rad, d["tear"] * rad
    wx, wy, far = d["wind"]
    q = np.hypot(wx, wy)
    ring = (d["r"][0], d["r"][1], a0, a1, tear, wx / q, wy / q, far, d["folds"])
    area = abs(a1 - a0) * (d["r"][1] ** 2 - d["r"][0] ** 2) / 2 * w * w
    n = int(area * density * 1.25)
    l = np.array([-.45, -.62, .64]); l /= np.linalg.norm(l)
    half = l + np.array([0, 0, 1.]); half /= np.linalg.norm(half)
    parts = 4
    col, cov, top, wind = (np.zeros((parts, h, w + 2 * m), np.float32) for _ in range(4))
    grains(n, parts, w, h, ring, *kind["centre"], kind["seed"] + 50 * i, np.concatenate([l, half]), col, cov, top, wind, m)
    col, cov, top, wind = col.sum(0), cov.sum(0), top.sum(0), wind.sum(0)
    t = col / np.maximum(top, 1e-9)
    cover = 1 - np.exp(-cov * .62)
    return colours(t, d["colours"]), cover, wind / np.maximum(cov, 1e-9)


def draw(name, scale=1.):
    """The ground, and [(colour, cover, gust)] of the rings with a margin around; gust: how far the wind has the sand there, 0..1. The shadow that a ring
    throws on what lies below is part of its layer."""
    kind = KINDS[name]
    layers = []
    for i in range(len(kind["rings"])):
        col, cover, gust = ring_layer(kind, i, scale)
        s = gaussian_filter(cover, 26 * scale, mode="nearest")
        s = .30 * shift(s, (16 * scale, 10 * scale), order=1, mode="nearest")
        both = cover + (1 - cover) * s
        layers.append((col * (cover / np.maximum(both, 1e-4))[..., None], both, gust))
    return ground_of(kind, scale), layers
