#!/bin/bash
# The app: build.sh PACKS OUT [iphoneos|iphonesimulator] makes OUT/Harbor.app from what convert/pack.py made. Needs Xcode. The app is not signed.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); packs=$1; out=$2; sdk=${3:-iphoneos}
app=$out/Harbor.app; rm -rf "$app"; mkdir -p "$app/Frameworks" "$app/system"
target=arm64-apple-ios16.0; [ "$sdk" = iphonesimulator ] && target+=-simulator
xcrun -sdk "$sdk" clang -target "$target" -std=gnu11 -fobjc-arc -fno-strict-aliasing -O2 -g -Wall -Wno-unused-value -Wno-format-truncation \
    "-DBUILD=\"${BUILD:-local}\"" "$here"/main.m "$here"/start.m "$here"/film.m "$here"/radio.m "$here"/sound.m "$here"/movie.m "$here"/../kernel/*.c "$here"/../kernel/*.S "$here"/../kernel/gpu_apple.m \
    -framework UIKit -framework QuartzCore -framework Metal -framework CoreGraphics -framework Foundation -framework IOSurface -framework OpenGLES -framework AVFoundation -framework CoreMedia -framework CoreVideo -framework CoreBluetooth -framework CoreText -framework AudioToolbox -framework CoreHaptics -framework VideoToolbox -Wl,-headerpad,0x4000 -o "$app/Harbor"
rm -rf "$out/Harbor.dSYM"; [ -d "$app/Harbor.dSYM" ] && mv "$app/Harbor.dSYM" "$out/"
strip -x "$app/Harbor"
sed "s/@NUMBER@/${NUMBER:-1}/" "$here/Info.plist" > "$app/Info.plist"; plutil -convert binary1 "$app/Info.plist"
[ -s "$packs/index" ] && python3 "$here/bundle.py" "$packs" "$app"; true
