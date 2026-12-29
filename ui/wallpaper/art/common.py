"""What the glass and the sand pictures share: size, noise, colour, saving."""
import numpy as np
from numba import njit, prange
from PIL import Image

W, H = 1179, 2556
MARGIN, MARGIN_GLASS = 60, 160          # what a layer has beyond the screen, so that it can move
# iPhone 16. All places are in units of the width, y goes from 0 to H/W.


def rgb(text):
    """'#rrggbb' as linear light."""
    c = np.array([int(text[i:i + 2], 16) for i in (1, 3, 5)]) / 255
    return np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4).astype(np.float32)


def show(c):
    """Linear light to what a screen takes."""
    c = np.clip(c, 0, 1)
    return np.where(c <= .0031308, c * 12.92, 1.055 * c ** (1 / 2.4) - .055)


def ramp(t, stops):
    """Colours along t; stops: [(place, '#colour')...], blended smoothly in linear light."""
    at = np.array([s[0] for s in stops], np.float32)
    col = np.array([rgb(s[1]) for s in stops], np.float32)
    t = np.clip(t, at[0], at[-1])
    i = np.clip(np.searchsorted(at, t, side="right") - 1, 0, len(at) - 2)
    f = (t - at[i]) / (at[i + 1] - at[i])
    f = f * f * (3 - 2 * f)
    return col[i] * (1 - f)[..., None] + col[i + 1] * f[..., None]


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def grid(scale, aa, margin=0):
    """Places of the picture's points; aa times finer in both directions. A margin (in points of the picture) lies outside the screen on every side."""
    w = round(W * scale) * aa
    x = (np.arange(-margin * aa, w + margin * aa, dtype=np.float32) + .5) / w
    y = (np.arange(-margin * aa, round(H * scale) * aa + margin * aa, dtype=np.float32) + .5) / w
    return np.meshgrid(x, y)


def shrink(a, aa):
    h, w = a.shape[0] // aa, a.shape[1] // aa
    return a.reshape(h, aa, w, aa, -1).mean((1, 3))


@njit(cache=True)
def _hash(i, j, s):
    n = (i * 374761393 + j * 668265263 + s * 1274126177) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFFFFFF) / 0xFFFFFF


@njit(cache=True)
def noise(x, y, s):
    """Smooth noise from -1 to 1."""
    i, j = int(np.floor(x)), int(np.floor(y))
    u, v = x - i, y - j
    u, v = u * u * u * (u * (u * 6 - 15) + 10), v * v * v * (v * (v * 6 - 15) + 10)
    a, b, c, d = _hash(i, j, s), _hash(i + 1, j, s), _hash(i, j + 1, s), _hash(i + 1, j + 1, s)
    return 2 * (a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v) - 1


@njit(cache=True)
def fbm(x, y, s, n):
    t, a = 0., .5
    for k in range(n):
        t += a * noise(x, y, s + k)
        x, y, a = 1.6 * x + 1.2 * y + 7.1, -1.2 * x + 1.6 * y + 3.7, a * .5
    return t


def save(path, colour, alpha=None, seed=1):
    """Eight bits, with a little noise against bands."""
    rng = np.random.default_rng(seed)
    out = show(colour) * 255 + (rng.random(colour.shape[:2] + (1,)) - .5) * 1.6
    out = np.clip(out + .5, 0, 255).astype(np.uint8)
    if alpha is not None:
        out = np.dstack([out, np.clip(alpha * 255 + rng.random(alpha.shape), 0, 255).astype(np.uint8)])
    Image.fromarray(out).save(path)


def ground_of(kind, scale):
    x, y = grid(scale, 1)
    col = ramp(y / (H / W) + .05 * np.sin(2.6 * x + 1.1) - .025, kind["ground"])
    gx, gy, gr, gc, power = kind["glow"]
    g = np.exp(-(((x - gx) / gr) ** 2 + ((y - gy) / gr) ** 2) * 1.4)[..., None] * power
    return col * (1 - g) + rgb(gc) * g
