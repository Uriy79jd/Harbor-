#!/bin/bash
# The weather app's own library: build.sh OUT makes OUT/arm64-v8a/libweathersky.so (needs gcc-aarch64-linux-gnu, libgles-dev and libegl-dev).
# build.sh OUT try makes OUT/try for this computer, which draws single pictures of the sky (try.c).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); mkdir -p "$1"; out=$(cd "$1" && pwd); tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
for f in clouds sky; do echo "static const char ${f}_text[] ="; sed 's/ *\/\/ .*$//; s/\\/\\\\/g; s/"/\\"/g; s/^/"/; s/$/\\n"/' "$here/$f.frag"; echo ';'; done > "$tmp/shaders.h"
if [ "${2:-}" = try ]; then gcc -O2 -Wall -I"$tmp" -I"$here" "$here/try.c" "$here/sky.c" -o "$out/try" -lEGL -lGLESv2 -lm; exit; fi
# The system's libraries only have to be named for the linker; their functions are found when the app starts.
needs=()
for l in libace_napi.z.so libace_ndk.z.so libEGL.so libGLESv3.so libnative_vsync.so libnative_window.so libhilog_ndk.z.so libc.so; do
    aarch64-linux-gnu-gcc -shared -nostdlib -x c /dev/null -Wl,-soname,$l -o "$tmp/$l"; needs+=("$tmp/$l"); done
mkdir -p "$out/arm64-v8a"
aarch64-linux-gnu-gcc -O2 -fPIC -shared -nostdlib -ffixed-x18 -mno-outline-atomics -fno-stack-protector -U_FORTIFY_SOURCE -DEGL_NO_X11 -D_GNU_SOURCE -Wall -I"$tmp" -I"$here" \
    -isystem /usr/include -Wl,--hash-style=both -Wl,-z,max-page-size=65536 -Wl,--no-as-needed -Wl,-soname,libweathersky.so "$here/sky.c" "$here/screen.c" "${needs[@]}" -o "$out/arm64-v8a/libweathersky.so"
