#!/usr/bin/env python3
"""Draws the letters (Inter, SIL Open Font License) and Harbor's own symbols into one picture of distances, overlay/system/etc/harbor/letters,
from which the home program can draw them sharp at any size. make_letters.py <folder with Inter's .otf files> [preview.png]"""
import math, os, struct, sys
import cv2, numpy as np
from PIL import Image, ImageDraw, ImageFont
fonts = sys.argv[1]
TEXT = "".join(map(chr, range(32, 127))) + "\u2019\u201c\u201d\u2013\u2026\u00b7\u00b0\u2022\u2014\u2018\u20ac\u2039\u203a\u2212\u00d7\u00f7" + "".join(map(chr, [*range(0xa1, 0xad), 0xae, *range(0xb1, 0xb7), *range(0xb8, 0x100), 0x105, 0x107, 0x10d, 0x119, 0x11f, 0x131, 0x141, 0x142, 0x144, 0x151, 0x15b, 0x15e, 0x15f, 0x160, 0x161, 0x171, 0x17a, 0x17c, 0x17d, 0x17e]))
FACES = [("Inter-Regular.otf", 48, TEXT), ("Inter-Medium.otf", 48, TEXT), ("Inter-SemiBold.otf", 48, TEXT), ("InterDisplay-Light.otf", 128, "0123456789:%Of.,-+ e")]
MONO = ("/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", 40, "".join(map(chr, range(32, 127))))          # the terminal
HUGE = ("InterDisplay-SemiBold.otf", 176, "0123456789:")          # the lock screen's clock, with distances that reach further: it is made of glass
SPREAD, UP = 6, 8           # how far distances reach, in the picture's pixels; how much larger shapes are drawn first
W = 2048
shelf = [0, 0, 0]
rows, entries, kerns = [], [], []
atlas = np.zeros((3072, W), np.uint8)

def place(cell):
    h, w = cell.shape
    if shelf[0] + w + 1 > W: shelf[1] += shelf[2] + 1; shelf[0] = shelf[2] = 0
    x, y = shelf[0], shelf[1]
    atlas[y:y + h, x:x + w] = cell
    shelf[0] += w + 1
    shelf[2] = max(shelf[2], h)
    return x, y

def distances(big, reach=SPREAD):
    """big: 0 or 255, UP times larger, with SPREAD * UP of room on every side."""
    inside, outside = cv2.distanceTransform(big, cv2.DIST_L2, 5), cv2.distanceTransform(255 - big, cv2.DIST_L2, 5)
    d = (inside - outside) / (UP * reach)
    d = cv2.resize(d.astype(np.float32), (big.shape[1] // UP, big.shape[0] // UP), interpolation=cv2.INTER_AREA)
    return np.clip(128 + d * 127, 0, 255).astype(np.uint8)

for f, (name, em, chars), reach in [(i, x, SPREAD) for i, x in enumerate(FACES)] + [(5, HUGE, 18), (6, MONO, SPREAD)]:
    font = ImageFont.truetype(os.path.join(fonts, name), em * UP)
    ascent, _ = font.getmetrics()
    for c in chars:
        adv = font.getlength(c) / (em * UP)
        l, t, r, b = font.getbbox(c, anchor="ls")
        if r <= l or b <= t: entries.append((f, ord(c), adv, 0, 0, 0, 0, 0, 0, 0, 0)); continue
        m = reach * UP
        l0, t0 = (l - m) // UP * UP, (t - m) // UP * UP
        w, h = -(-(r + m - l0) // UP) * UP, -(-(b + m - t0) // UP) * UP
        im = Image.new("L", (w, h), 0)
        ImageDraw.Draw(im).text((-l0, -t0), c, fill=255, font=font, anchor="ls")
        cell = distances(((np.array(im) > 127) * 255).astype(np.uint8), reach)
        x, y = place(cell)
        s = em * UP
        entries.append((f, ord(c), adv, l0 / s, t0 / s, (l0 + w) / s, (t0 + h) / s, x, y, x + cell.shape[1], y + cell.shape[0]))
    letters = [c for c in chars if c.isalnum() or c in ".,'\u2019-:"]
    alone = {c: font.getlength(c) for c in letters}
    for a in letters:
        for b in letters:
            k = (font.getlength(a + b) - alone[a] - alone[b]) / (em * UP)
            if abs(k) > 0.004: kerns.append((f, ord(a), ord(b), k))

# Symbols, in a square of 24.
S, P, B = 64, 64 / 24, 1024                             # pixels of a symbol, per unit; symbols are numbered from B
def arc(cx, cy, r, a, b, n=48): return [(cx + r * math.cos(math.radians(a + (b - a) * i / n)), cy + r * math.sin(math.radians(a + (b - a) * i / n))) for i in range(n + 1)]
def box(x0, y0, x1, y1, r):
    return arc(x1 - r, y0 + r, r, -90, 0, 8) + arc(x1 - r, y1 - r, r, 0, 90, 8) + arc(x0 + r, y1 - r, r, 90, 180, 8) + arc(x0 + r, y0 + r, r, 180, 270, 8) + [(x1 - r, y0)]
wheel = [arc(12, 12, 6.3, 0, 360), arc(12, 12, 1.7, 0, 360)] + [[(12 + 1.9 * math.cos(i * math.pi / 4), 12 + 1.9 * math.sin(i * math.pi / 4)), (12 + 9.9 * math.cos(i * math.pi / 4), 12 + 9.9 * math.sin(i * math.pi / 4))] for i in range(8)]
drop = [(12, 2.8)] + arc(12, 14.6, 6.4, -30, 210, 60) + [(12, 2.8)]
moon = arc(12, 12, 8.6, -62, 208, 60) + arc(8.2, 7.6, 7.7, 122, 10, 40)[:0]
crescent = arc(12, 12, 8.8, 0, 270, 60) + arc(19.0, 5.0, 7.1, 180, 90, 40)
gear_teeth = [q for i in range(8) for q in (lambda a: [(12 + r * math.cos(a + d), 12 + r * math.sin(a + d)) for r, d in ((7.6, -.235), (9.9, -.165), (9.9, .165), (7.6, .235))])(i * math.pi / 4)]
SYMBOLS = [ # name, width of the line, lines, shapes to fill, shapes to cut out
    ("wheel", 1.9, wheel, [], []), ("prompt", 2.0, [[(5, 6.5), (11, 12), (5, 17.5)], [(13, 17.5), (19.5, 17.5)]], [], []),
    ("lines", 2.0, [[(4.5, 6.5), (19.5, 6.5)], [(4.5, 12), (13, 12)], [(4.5, 17.5), (16.5, 17.5)]], [], []),
    ("check", 2.2, [[(4.8, 12.6), (9.8, 17.4), (19.4, 6.6)]], [], []),
    ("back", 1.8, [[(15, 4.8), (7.8, 12), (15, 19.2)]], [], []), ("home", 1.7, [arc(12, 12, 6.9, 0, 360)], [], []), ("recents", 1.7, [box(5.5, 5.5, 18.5, 18.5, 3.4)], [], []),
    ("wifi", .7, [], [arc(12, 19.6, 14.0, -134, -46, 40) + arc(12, 19.6, 10.9, -46, -134, 40), arc(12, 19.6, 8.9, -134, -46, 40) + arc(12, 19.6, 5.9, -46, -134, 40), [(12, 19.6)] + arc(12, 19.6, 4.0, -134, -46, 24)], []),
    ("nowifi", 2.0, [arc(12, 18.8, 13.0, -131, -49), arc(12, 18.8, 8.4, -131, -49), [(4.5, 3.8), (19.5, 20.2)]], [arc(12, 18, 2.3, 0, 360)], []),
    ("cell", .6, [], [box(2.6, 14.6, 6.4, 19.4, 1.1), box(7.6, 11.4, 11.4, 19.4, 1.1), box(12.6, 8.0, 16.4, 19.4, 1.1), box(17.6, 4.6, 21.4, 19.4, 1.1)], []),
    ("sun", 2.2, [[(12 + 7.9 * math.cos(i * math.pi / 4), 12 + 7.9 * math.sin(i * math.pi / 4)), (12 + 9.7 * math.cos(i * math.pi / 4), 12 + 9.7 * math.sin(i * math.pi / 4))] for i in range(8)], [arc(12, 12, 5.0, 0, 360)], []),
    ("sound", 1.9, [arc(12.2, 12, 4.4, -48, 48, 20), arc(12.2, 12, 8.4, -48, 48, 24)], [[(2.4, 9.6), (3.4, 8.7), (6.6, 8.7), (11.4, 4.4), (12.4, 4.9), (12.4, 19.1), (11.4, 19.6), (6.6, 15.3), (3.4, 15.3), (2.4, 14.4)]], []),
    ("battery", 1.8, [box(2.6, 7.4, 19.4, 16.6, 2.8), [(21.8, 10.8), (21.8, 13.2)]], [], []),
    ("charging", 1.0, [], [[(13.4, 2.6), (5.6, 13.4), (11.2, 13.4), (10.2, 21.4), (18.4, 10.2), (12.6, 10.2)]], []),
    ("torch", 1.6, [], [[(7, 2.6), (17, 2.6), (17, 6.6), (14.6, 10.2), (14.6, 20), (13.4, 21.4), (10.6, 21.4), (9.4, 20), (9.4, 10.2), (7, 6.6)]], [box(11.1, 11.6, 12.9, 15.4, 0.9)]),
    ("moon", .6, [], [[(20.6, 14.2)] + arc(11.6, 12.2, 9.2, 12, 265, 60) + arc(17.6, 7.2, 7.6, 205, 66, 44)[0:]], []),
    ("cup", 1.8, [arc(16.6, 11.2, 3.2, -80, 80), [(4.6, 20), (17.2, 20)]], [[(4.2, 7), (16.8, 7)] + arc(12.6, 12.8, 4.2, 0, 90, 12) + arc(8.4, 12.8, 4.2, 90, 180, 12)], []),
    ("drop", 1.4, [drop], [drop], []), ("chevron", 1.9, [[(9.4, 5.4), (15.8, 12), (9.4, 18.6)]], [], []),
    ("clock", 1.8, [], [arc(12, 12, 9.2, 0, 360)], [[(11.1, 6.2), (12.9, 6.2), (12.9, 11.5), (16.6, 13.7), (15.7, 15.2), (11.1, 12.5)]]),
    ("info", 2.4, [[(12, 11), (12, 17)]], [arc(12, 7.2, 1.5, 0, 360)], []),
    ("chip", 1.9, [box(6, 6, 18, 18, 2.6)] + [[(x, y0), (x, y1)] for x in (9.6, 14.4) for y0, y1 in ((2.6, 5.4), (18.6, 21.4))] + [[(x0, y), (x1, y)] for y in (9.6, 14.4) for x0, x1 in ((2.6, 5.4), (18.6, 21.4))], [box(9.8, 9.8, 14.2, 14.2, 1)], []),
    ("storage", 1.0, [], [box(3.2, 4.6, 20.8, 11.2, 2.4), box(3.2, 12.8, 20.8, 19.4, 2.4)], [arc(6.8, 7.9, 1.1, 0, 360), arc(6.8, 16.1, 1.1, 0, 360)]),
    ("windows", 1.9, [box(3.4, 7.6, 16.4, 20.6, 3), [(8, 3.8), (17.4, 3.8)] + arc(17.2, 7, 3.2, -90, 0, 12) + [(20.4, 16)]], [], []),
    ("power", 2.2, [arc(12, 13, 8, -55, 235), [(12, 3), (12, 11.6)]], [], []), ("cross", 2.2, [[(6, 6), (18, 18)], [(18, 6), (6, 18)]], [], []),
    ("phone", 1.9, [box(6.4, 2.6, 17.6, 21.4, 3), [(10.6, 18.4), (13.4, 18.4)]], [], []),
    ("copy", 1.9, [box(8.4, 8.4, 20.4, 20.4, 3), [(5, 15.6), (4.4, 15.4)] + arc(6.6, 6.6, 3, 180, 270, 12) + [(12.8, 3.6), (14.6, 4), (15.6, 5)]], [], []),
    ("gear", 1.0, [], [gear_teeth], [arc(12, 12, 3.5, 0, 360)]),
    ("plus", 2.0, [[(12, 5), (12, 19)], [(5, 12), (19, 12)]], [], []), ("minus", 2.0, [[(5, 12), (19, 12)]], [], []),
    ("times", 2.0, [[(6.6, 6.6), (17.4, 17.4)], [(17.4, 6.6), (6.6, 17.4)]], [], []), ("divide", 2.0, [[(5, 12), (19, 12)]], [arc(12, 6.4, 1.6, 0, 360), arc(12, 17.6, 1.6, 0, 360)], []),
    ("equals", 2.0, [[(5.4, 8.8), (18.6, 8.8)], [(5.4, 15.2), (18.6, 15.2)]], [], []),
    ("folder", 1.6, [[(3.4, 17), (3.4, 6.8)] + arc(5.6, 6.8, 2.2, 180, 270, 8) + [(9, 4.6), (11.4, 7.2), (18.4, 7.2)] + arc(18.4, 9.4, 2.2, -90, 0, 8) + arc(18.4, 17.2, 2.2, 0, 90, 8) + arc(5.6, 17.2, 2.2, 90, 180, 8)], [], []),
    ("folder_full", 1.2, [], [[(3, 9.6), (3, 6.8)] + arc(5.4, 6.6, 2.4, 180, 270, 8) + [(9.2, 4.2), (11.6, 6.8), (18.6, 6.8)] + arc(18.6, 9.2, 2.4, -90, 0, 8) + arc(18.6, 17.4, 2.4, 0, 90, 8) + arc(5.4, 17.4, 2.4, 90, 180, 8)], []),
    ("page", 1.6, [[(13.6, 3.4), (18.8, 8.6), (18.8, 18.4)] + arc(16.6, 18.4, 2.2, 0, 90, 8) + arc(7.4, 18.4, 2.2, 90, 180, 8) + arc(7.4, 5.6, 2.2, 180, 270, 8) + [(13.6, 3.4), (13.6, 8.6), (18.8, 8.6)]], [], []),
    ("pencil", 1.7, [[(4.6, 19.4), (5.6, 14.8), (15.8, 4.6), (19.4, 8.2), (9.2, 18.4), (4.6, 19.4)], [(13.4, 7), (17, 10.6)]], [], []),
    ("compose", 1.7, [[(12, 4.4), (7, 4.4)] + arc(7, 7, 2.6, 270, 180, 8) + [(4.4, 17)] + arc(7, 17, 2.6, 180, 90, 8) + [(17, 19.6)] + arc(17, 17, 2.6, 90, 0, 8) + [(19.6, 12)], [(10, 14), (10.6, 11), (18, 3.6), (20.4, 6), (13, 13.4), (10, 14)]], [], []),
    ("trash", 1.6, [[(4.4, 6.6), (19.6, 6.6)], [(9, 6.4), (9, 4), (15, 4), (15, 6.4)], [(6, 6.8), (7, 20), (17, 20), (18, 6.8)], [(10.2, 10.4), (10.4, 16.4)], [(13.8, 10.4), (13.6, 16.4)]], [], []),
    ("search", 1.9, [arc(10.6, 10.6, 6.4, 0, 360), [(15.4, 15.4), (20.2, 20.2)]], [], []),
    ("erase", 1.6, [[(8.2, 5.6), (19, 5.6)] + arc(19, 7.8, 2.2, -90, 0, 6) + arc(19, 16.2, 2.2, 0, 90, 6) + [(8.2, 18.4), (2.4, 12), (8.2, 5.6)], [(11.4, 9.2), (17, 14.8)], [(17, 9.2), (11.4, 14.8)]], [], []),
    ("shift", 1.7, [[(12, 3.8), (3.8, 12.2), (8, 12.2), (8, 19.4), (16, 19.4), (16, 12.2), (20.2, 12.2), (12, 3.8)]], [], []),
    ("shift_on", 1.7, [[(12, 3.8), (3.8, 12.2), (8, 12.2), (8, 19.4), (16, 19.4), (16, 12.2), (20.2, 12.2), (12, 3.8)]], [[(12, 3.8), (3.8, 12.2), (8, 12.2), (8, 19.4), (16, 19.4), (16, 12.2), (20.2, 12.2)]], []),
    ("enter", 1.8, [[(19.6, 6), (19.6, 12.6), (4.8, 12.6)], [(9, 8.2), (4.6, 12.6), (9, 17)]], [], []), ("down", 1.8, [[(5.4, 9.4), (12, 15.8), (18.6, 9.4)]], [], []),
    ("play", 1.6, [[(7.6, 4.8), (19, 12), (7.6, 19.2), (7.6, 4.8)]], [[(7.6, 4.8), (19, 12), (7.6, 19.2)]], []), ("pause", 3.0, [[(8.4, 6), (8.4, 18)], [(15.6, 6), (15.6, 18)]], [], []),
    ("lock", 2.0, [[(7.9, 11), (7.9, 7.6)] + arc(12, 7.6, 4.1, 180, 360) + [(16.1, 11)]], [box(4.8, 10.4, 19.2, 21, 3.4)], []),
    ("pulse", 1.8, [[(2.8, 12.6), (7, 12.6), (9.6, 5.4), (13.8, 19), (16.4, 12.6), (21.2, 12.6)]], [], []), ("up", 2.0, [[(12, 19), (12, 5.4)], [(6, 11.2), (12, 5.2), (18, 11.2)]], [], []),
    ("stop", 1.0, [], [box(6.4, 6.4, 17.6, 17.6, 2.4)], []), ("picture", 1.6, [box(3.4, 4.8, 20.6, 19.2, 3), [(3.8, 16.4), (9, 11.4), (13.4, 15.6), (16, 13.2), (20.2, 17)]], [arc(15.4, 9.2, 1.6, 0, 360)], []),
    ("smile", 1.6, [arc(12, 12, 9, 0, 360), arc(12, 12.6, 4.6, 20, 160)], [arc(9, 9.6, 1.2, 0, 360), arc(15, 9.6, 1.2, 0, 360)], []),
    ("globe", 1.6, [arc(12, 12, 9, 0, 360), [(3, 12), (21, 12)], [(12 + 4.1 * math.cos(t / 20 * math.pi), 12 + 9 * math.sin(t / 20 * math.pi)) for t in range(41)]], [], []),
    ("reload", 1.8, [arc(12, 12.4, 7.6, -50, 250), [(18.4, 2.8), (17.7, 7.3), (13.2, 6.9)]], [], []),
    ("camera", 1.0, [], [[(2.4, 9), (2.4, 9)] + arc(5.0, 8.6, 2.6, 180, 270, 8) + [(7.4, 6.0), (8.8, 4.0), (15.2, 4.0), (16.6, 6.0)] + arc(19.0, 8.6, 2.6, 270, 360, 8) + arc(19.0, 17.4, 2.6, 0, 90, 8) + arc(5.0, 17.4, 2.6, 90, 180, 8)], [arc(12, 12.8, 4.7, 0, 360)]),
    ("flip", 1.9, [arc(12, 12, 8.2, 195, 335), arc(12, 12, 8.2, 15, 155), [(20.6, 4.6), (19.6, 8.7), (15.4, 8.0)], [(3.4, 19.4), (4.4, 15.3), (8.6, 16.0)]], [], []),
    ("dot", 1.0, [], [arc(12, 12, 9, 0, 360)], []),
]
UP2 = UP
for n, (name, width, strokes, fills, cuts) in enumerate(SYMBOLS):
    size = (S + 2 * SPREAD) * UP2
    big = np.zeros((size, size), np.uint8)
    at = lambda q: (int(round((q[0] * P + SPREAD) * UP2 * 16)), int(round((q[1] * P + SPREAD) * UP2 * 16)))
    for shape in fills: cv2.fillPoly(big, [np.array([at(q) for q in shape], np.int32)], 255, cv2.LINE_AA, 4)
    for s in strokes:
        for a, b in zip(s, s[1:]): cv2.line(big, at(a), at(b), 255, int(round(width * P * UP2)), cv2.LINE_AA, 4)
    for shape in cuts: cv2.fillPoly(big, [np.array([at(q) for q in shape], np.int32)], 0, cv2.LINE_AA, 4)
    cell = distances(((big > 127) * 255).astype(np.uint8))
    x, y = place(cell)
    m = SPREAD / S
    entries.append((4, B + n, 1, -m, -m, 1 + m, 1 + m, x, y, x + cell.shape[1], y + cell.shape[0]))
H = -(-(shelf[1] + shelf[2] + 1) // 4) * 4
here = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
with open(os.path.join(here, "overlay/system/etc/harbor/letters"), "wb") as f:
    f.write(struct.pack("<4I", 0x31544c48, W | H << 16, len(entries), len(kerns)))
    for e in entries: f.write(struct.pack("<2I5f4H", e[0], e[1], *e[2:7], *map(int, e[7:])))
    for k in kerns: f.write(struct.pack("<2If", k[0] << 16 | k[1], k[2], k[3]))
    f.write(atlas[:H].tobytes())
with open(os.path.join(here, "home/symbols.h"), "w") as f:
    f.write("/* Written by tools/make_letters.py. */\n#pragma once\nenum Symbol { " + ", ".join(f"sym_{s[0]} = {B + i}" for i, s in enumerate(SYMBOLS)) + " };\n")
print(f"{len(entries)} letters and symbols, {len(kerns)} pairs, {W} x {H}")
if len(sys.argv) > 2: cv2.imwrite(sys.argv[2], ((atlas[:H] > 127) * 255).astype(np.uint8))
