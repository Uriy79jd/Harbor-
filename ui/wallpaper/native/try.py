#!/usr/bin/env python3
"""A film of a live wallpaper without a phone: try.py TRY(from build.sh) NAME OUT.mp4 SECONDS TOUCHES [WIDTH HEIGHT]"""
import json, os, struct, subprocess, sys
import numpy as np
from PIL import Image
tool, name, out, secs, touches = sys.argv[1:6]
w, h = (int(v) for v in sys.argv[6:8]) if len(sys.argv) > 6 else (394, 854)
folder = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../files", name)
a = json.load(open(f"{folder}/about.json"))
g = np.array(a.get("grains", []), np.float32).reshape(-1, 7)
flat = lambda k, n: (sum(a.get(k, []), []) + [0.] * n)[:n]
data = struct.pack("<3i", a["kind"] == "glass", len(a["layers"]), len(g)) + struct.pack("<2f", *a.get("wind", (0, 0))) + struct.pack("<12f", *flat("layers", 12)) + struct.pack("<9f", *flat("discs", 9))
g[:, 4:] /= 255
data += np.hstack([g, np.zeros((len(g), 1), np.float32)]).astype("<f4").tobytes()
for f in ("ground.jpg", "1.webp", "2.webp", "3.webp", "gust.png"):
    if os.path.exists(f"{folder}/{f}"):
        i = Image.open(f"{folder}/{f}").convert("RGBA"); data += struct.pack("<2i", *i.size) + i.tobytes()
    else:
        data += struct.pack("<2i", 0, 0)
p = subprocess.run([tool, str(w), str(h), "30", secs, touches], input=data, stdout=subprocess.PIPE, check=True)
subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{w}x{h}", "-r", "30", "-i", "-", "-pix_fmt", "yuv420p", "-crf", "16", out], input=p.stdout, check=True)
