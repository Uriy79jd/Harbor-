#!/usr/bin/env python3
"""Print the useful part of an Apple crash report (.ips)."""
import json, sys
head, body = open(sys.argv[1]).read().split("\n", 1)
r = json.loads(body)
print("exception:", r.get("exception"), r.get("termination"))
images = r.get("usedImages", [])
for i, t in enumerate(r.get("threads", [])):
    print(f"thread {i} {t.get('name') or t.get('queue') or ''}{' CRASHED' if t.get('triggered') else ''}")
    for f in t.get("frames", [])[:14 if t.get("triggered") else 6]:
        name = images[f["imageIndex"]].get("name", "?") if f.get("imageIndex", -1) < len(images) else "?"
        print(f"    {name} {f.get('symbol', hex(f.get('imageOffset', 0)))} +{f.get('symbolLocation', 0)}")
