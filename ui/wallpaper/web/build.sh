#!/bin/bash
# The page on which the wallpapers can be tried with a finger: build.sh OUT makes OUT/index.html beside links to the pictures.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); mkdir -p "$1"; bash "$here/../native/build.sh" "$1" web
python3 - "$here" "$1" <<'P'
import base64, sys
here, out = sys.argv[1:]
page = open(f"{here}/page.html").read()
page = page.replace("@WASM@", base64.b64encode(open(f"{out}/move.wasm", "rb").read()).decode()).replace("@FRAG@", open(f"{here}/../native/wall.frag").read())
open(f"{out}/index.html", "w").write(page)
P
rm "$1/move.wasm"; cp -r "$here"/../files/* "$1"/
