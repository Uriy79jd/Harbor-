#!/bin/bash
# Fetch the whole OpenHarmony 7.0 system that Harbor runs: get_system.sh <folder>
# It is the arm64 system image of the Eclipse Oniro project, unmodified. The result is what package_system.py takes: system/, vendor/,
# links.txt (the image's own links), LICENSE and NOTICE.txt. Needs curl, unzip and debugfs (e2fsprogs); not root.
set -euo pipefail
out=${1:?where to}; mkdir -p "$out"; out=$(cd "$out" && pwd)
url=https://github.com/eclipse-oniro4openharmony/device_board_oniro/releases/download/v7.0.7/oniro_emulator_arm64.zip
sum=8f7b373fc3068bb37ab3cc09fa1b2661bee9434503c5e53afba47fcabecafcb3
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
curl -fsSL --retry 3 -o "$work/image.zip" "$url"
echo "$sum  $work/image.zip" | { command -v sha256sum >/dev/null && sha256sum -c - || shasum -a 256 -c -; }
unzip -q "$work/image.zip" images/system.img images/vendor.img images/LICENSE -d "$work"; rm "$work/image.zip"
mkdir "$work/s" "$work/v"
# debugfs cannot change owners without being root, and says so for every file; nothing here depends on owners.
debugfs -R "rdump /system $work/s" "$work/images/system.img" >/dev/null 2>&1; rm "$work/images/system.img"
debugfs -R "rdump / $work/v" "$work/images/vendor.img" >/dev/null 2>&1; rm "$work/images/vendor.img"
rm -rf "$out/system" "$out/vendor"; mv "$work/s/system" "$out/system"; rm -rf "$work/v/lost+found"; mv "$work/v" "$out/vendor"
[ -x "$out/system/bin/init" ] && [ -d "$out/vendor/etc" ] || { echo "The image could not be read"; exit 1; }
python3 - "$out" <<'PY' > "$out/links.txt"
import os, sys
root = sys.argv[1]
for top in ("system", "vendor"):
    for d, dirs, files in os.walk(os.path.join(root, top)):
        for f in sorted(dirs + files):
            p = os.path.join(d, f)
            if os.path.islink(p):
                print("/" + os.path.relpath(p, root), os.readlink(p))
PY
cp "$work/images/LICENSE" "$out/LICENSE"; cp "$out/system/etc/NOTICE.txt" "$out/NOTICE.txt"
echo "$(find "$out/system" "$out/vendor" -type f | wc -l) files, $(wc -l < "$out/links.txt") links, $(du -sh "$out" | cut -f1)"
