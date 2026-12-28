#!/bin/bash
# The stock OpenHarmony 7.0 system, unmodified: get_system.sh FOLDER
# It is the arm64 image that the Eclipse Oniro project releases. FOLDER gets system/, vendor/ and links.txt (the image's symbolic links, one
# "path target" a line), plus its licence texts. Needs curl, unzip and debugfs (e2fsprogs), and no root.
set -euo pipefail
release=https://github.com/eclipse-oniro4openharmony/device_board_oniro/releases/download/v7.0.7/oniro_emulator_arm64.zip
sum=8f7b373fc3068bb37ab3cc09fa1b2661bee9434503c5e53afba47fcabecafcb3
mkdir -p "${1:?which folder}"; out=$(cd "$1" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
curl -fsSL --retry 3 -o "$tmp/image.zip" "$release"
if command -v sha256sum >/dev/null; then echo "$sum  $tmp/image.zip" | sha256sum -c -; else echo "$sum  $tmp/image.zip" | shasum -a 256 -c -; fi
unzip -q "$tmp/image.zip" images/system.img images/vendor.img images/LICENSE -d "$tmp"
mkdir "$tmp/s" "$tmp/v"
# debugfs complains about every owner it cannot set; owners do not matter here.
debugfs -R "rdump /system $tmp/s" "$tmp/images/system.img" >/dev/null 2>&1
debugfs -R "rdump / $tmp/v" "$tmp/images/vendor.img" >/dev/null 2>&1
rm -rf "$out/system" "$out/vendor" "$tmp/v/lost+found"
mv "$tmp/s/system" "$out/system"; mv "$tmp/v" "$out/vendor"
[ -f "$out/system/bin/init" ] && [ -d "$out/vendor/etc" ] || { echo "The image could not be read"; exit 1; }
cd "$out"
find system vendor -type l | LC_ALL=C sort | while read -r l; do echo "/$l $(readlink "$l")"; done > links.txt
find system vendor -type l -delete
cp "$tmp/images/LICENSE" LICENSE; cp system/etc/NOTICE.txt NOTICE.txt
echo "$(find system vendor -type f | wc -l) files, $(wc -l < links.txt) links"
