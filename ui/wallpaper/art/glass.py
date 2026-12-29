"""Wallpapers of glass discs: Two or three thick discs, each with a lit rim, the lower ones with fine grooves that crowd together
where the discs come close. Drawn by make.py."""
import numpy as np

from common import MARGIN_GLASS, grid, ground_of, ramp, rgb, shrink, smooth

AA = 3

# ground: colours from top to bottom. discs from the lowest up: x, y, r; face: colours along the direction "way"; rim: colours from the edge inwards
KINDS = {
    "tide": dict(
        ground=[(0, "#8fa3bd"), (.35, "#6d7f9e"), (.7, "#3c4663"), (1, "#232a42")], glow=(.05, .55, .9, "#a9c4e0", .5),
        shine=((-.95, .55, .15, .020, .50), (1.05, .50, .050, .008, .80)),
        discs=[
            dict(x=.30, y=1.42, r=.86, way=(-.55, .85), dark=(.95, 1.75, .42), grooves=15,
                 face=[(0, "#dfe9f4"), (.25, "#7fb2e4"), (.48, "#2a49c9"), (.66, "#0b1240"), (.8, "#1c39b8"), (.93, "#3cc3dc"), (1, "#e9f4f6")],
                 rim=["#f3efe9", "#e08a3c", "#d8452f", "#efe3ea", "#4fd2de"]),
            dict(x=.13, y=1.13, r=.72, way=(-.35, .94), dark=(.30, 1.0, .50), grooves=0,
                 face=[(0, "#eef2f8"), (.24, "#aebcec"), (.46, "#3f63dc"), (.62, "#12308f"), (.78, "#2c6a9c"), (.9, "#8fc4d0"), (1, "#dde9ee")],
                 rim=["#ffffff", "#c9d8ff", "#5a78e8", "#ffffff", "#f0a060"]),
        ]),
    "ember": dict(
        ground=[(0, "#2a1636"), (.4, "#43203f"), (.75, "#2a1430"), (1, "#150a1c")], glow=(.75, .5, .8, "#b0466a", .45),
        discs=[
            dict(x=.60, y=1.56, r=.90, way=(.35, -.94), dark=(.45, 1.0, .40), grooves=17,
                 face=[(0, "#f7c9a0"), (.22, "#ee7d4e"), (.45, "#c22a52"), (.64, "#3d0b34"), (.8, "#a31f5c"), (.93, "#ffa25e"), (1, "#ffe9cc")],
                 rim=["#fff1dc", "#ffc04d", "#ff6a3c", "#ffd7e2", "#b06bff"]),
            dict(x=.70, y=1.88, r=.82, way=(.30, -.95), dark=(.72, 1.55, .52), grooves=0,
                 face=[(0, "#ffd9b0"), (.2, "#ff9a5a"), (.42, "#e8436a"), (.62, "#6a1657"), (.8, "#a8306f"), (.92, "#ffb087"), (1, "#fff0dc")],
                 rim=["#ffffff", "#ffd9a8", "#ff7f66", "#ffffff", "#c79bff"]),
        ]),
    "lagoon": dict(
        ground=[(0, "#dfe9e6"), (.4, "#bfd4d3"), (.75, "#93b1b8"), (1, "#6d8c9b")], glow=(.8, .3, .9, "#ffffff", .5),
        discs=[
            dict(x=.86, y=.86, r=.66, way=(.6, -.8), dark=(.66, .62, .32), grooves=12,
                 face=[(0, "#e9f7ee"), (.25, "#8fdcc4"), (.48, "#1fa39a"), (.66, "#07474f"), (.82, "#1c8f98"), (.93, "#a9ecc9"), (1, "#f7fdf4")],
                 rim=["#ffffff", "#f5d58a", "#f09a7a", "#ffffff", "#8fe6d8"]),
            dict(x=.66, y=1.14, r=.62, way=(.5, -.86), dark=(.52, 1.05, .36), grooves=13,
                 face=[(0, "#f2f6ee"), (.24, "#a9dfe2"), (.46, "#3f9fc4"), (.64, "#0f3f6d"), (.8, "#2b86a8"), (.92, "#b5ead6"), (1, "#fbfff8")],
                 rim=["#ffffff", "#ffd99a", "#e88fa0", "#ffffff", "#8bd6f0"]),
            dict(x=.40, y=1.36, r=.56, way=(-.2, .98), dark=(.36, 1.42, .44), grooves=0,
                 face=[(0, "#fbfdf8"), (.24, "#c5ece0"), (.46, "#58bfb4"), (.62, "#177480"), (.8, "#5bb3bd"), (.92, "#d5f3e6"), (1, "#ffffff")],
                 rim=["#ffffff", "#e6fff4", "#6fd6c4", "#ffffff", "#ffc79a"]),
        ]),
}


def disc(kind, i, x, y):
    """Colour (linear) and cover of disc number i."""
    d = kind["discs"][i]
    above = kind["discs"][i + 1] if i + 1 < len(kind["discs"]) else None
    r = d["r"]
    dx, dy = x - d["x"], y - d["y"]
    far = np.hypot(dx, dy)
    inside = (r - far) / r                              # 0 at the edge, 1 in the middle
    px = 1.2 * (x[0, 1] - x[0, 0])
    cover = smooth(-px, px, r - far)
    norm = np.maximum(far, 1e-6)
    ux, uy = dx / norm, dy / norm
    wx, wy = d["way"]
    if above:                                           # how far on the way from this rim to the rim of the disc above
        a = np.hypot(x - above["x"], y - above["y"]) - above["r"]
        t = np.clip((r - far) / np.maximum(r - far + np.maximum(a, 0), 1e-5), 0, 1)
        side = .5 + .5 * (ux * wx + uy * wy)            # 1 where the crescent faces "way"
        base = 1 - t
        tone = .93 - .62 * t ** .8 + .10 * np.sin(3.1 * side + 1.2)
        tone = np.clip(tone - .25 * (1 - side) * t, 0, 1)
        col = ramp(tone, d["face"])
        pale = smooth(.75, .1, side)[..., None]         # the far side is pale, as light falls through
        col = col * (1 - .75 * pale) + ramp(np.clip(.05 + .3 * t, 0, 1), d["face"]) * .75 * pale
        # grooves: a dark and a light line each
        n = d["grooves"]
        g = t ** .85 * n
        f = g - np.floor(g)
        wide = np.maximum(np.abs(np.gradient(g, axis=1)) + np.abs(np.gradient(g, axis=0)), 1e-4)
        soft = np.clip(1.6 - wide * 2.2, 0, 1)          # none where they would be finer than a point
        light = np.exp(-((f - .06) / np.maximum(.045, wide * .9)) ** 2)
        shade = np.exp(-((f - .90) / .13) ** 2)
        k = (soft * smooth(.02, .12, t))[..., None]
        col = col * (1 + k * (.10 * (f - .5))[..., None]) * (1 - .34 * k * shade[..., None]) + k * .20 * light[..., None] * (col ** .5 + .05)
        near = np.exp(-np.maximum(a, 0) / .05)          # the disc above throws a soft shadow
        col = col * (1 - .55 * near * smooth(-.6, .9, uy * .8 + .2))[..., None]
    else:
        bx, by, br = d["dark"]
        along = (dx * wx + dy * wy) / r                 # -1 .. 1 along the way
        bend = along * (.9 + .16 * (1 - inside) ** 2) + .10 * (ux * wy - uy * wx) * (1 - inside) ** 2 * (1 - along ** 2)
        tone = np.clip(.5 + .47 * bend, 0, 1)
        col = ramp(tone, d["face"])
        deep = np.exp(-(((x - bx) / br) ** 2 + ((y - by) / (br * .62)) ** 2))[..., None]
        col = col * (1 - .62 * deep) + ramp(np.full_like(tone, .62), d["face"]) * .62 * deep
        # light gathers along the edge, as in a thick lens
        lens = np.exp(-inside / .10)
        lit = .5 + .5 * (-ux * .55 - uy * .83)
        col = col * (1 - .35 * lens * (1 - lit))[..., None] + (lens * lit * .20)[..., None] * (rgb(d["face"][1][1]) + .25)
        # one soft reflection near the top, and a sharp one low on the other side
        ang = np.arctan2(uy, ux)
        for mid, span, at, thick, power in kind.get("shine", ((-2.25, .55, .17, .020, .55), (2.35, .60, .055, .009, .95))):
            turn = np.angle(np.exp(1j * (ang - mid)))
            arc = np.exp(-(turn / span) ** 2 * 1.6) * smooth(span * 1.7, 0, np.abs(turn))
            line = np.exp(-(((inside - at - .10 * turn ** 2) / (thick * (1.1 - .6 * np.abs(turn) / span).clip(.2))) ** 2))
            col = col + (arc * line * power)[..., None] * (1.02 - np.clip(col, 0, 1))
    # the rim: bands of colour that widen on the side "way"
    side = np.clip(.5 + .5 * (ux * wx + uy * wy), 0, 1)
    wide = (.0045 + .040 * side ** 2.2 if above else .0035 + .006 * side ** 2)
    q = np.maximum(r - far, 0) / wide
    names = d["rim"]
    bands = ramp(q, [(k / (len(names) - 1), c) for k, c in enumerate(names)])
    mix = smooth(1.15, .55, q)[..., None] * (.92 if above else .85)
    col = col * (1 - mix) + bands * mix
    return col, cover


def shadow(kind, x, y):
    """The shadow under all discs on the ground."""
    s = np.zeros_like(x)
    for d in kind["discs"]:
        far = np.hypot(x - d["x"] - .02, y - d["y"] - .07) - d["r"]
        s = np.maximum(s, np.exp(-np.maximum(far, 0) / .10))
    return s


def ground(kind, scale, x, y):
    return ground_of(kind, scale) * (1 - .38 * shrink(shadow(kind, x, y), AA))


def draw(name, scale=1.):
    """The ground, and [(colour, cover)] of the discs with a margin around."""
    kind, m = KINDS[name], round(MARGIN_GLASS * scale)
    back = ground(kind, scale, *grid(scale, AA))
    x, y = grid(scale, AA, m)
    layers = []
    for i in range(len(kind["discs"])):
        col, cover = disc(kind, i, x, y)
        c = shrink(cover, AA)
        layers.append((shrink(col * cover[..., None], AA) / np.maximum(c, 1e-4), c[..., 0]))
    return back, layers
