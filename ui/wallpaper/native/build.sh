#!/bin/bash
# The live wallpapers' library: build.sh OUT makes OUT/libharborwall.so for the phone (needs gcc-aarch64-linux-gnu, libgles-dev and libegl-dev).
# build.sh OUT try makes OUT/try for this computer (try.py). build.sh OUT web makes OUT/move.wasm (needs clang and lld).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); mkdir -p "$1"; out=$(cd "$1" && pwd); tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
{ echo "static const char wall_text[] ="; sed 's/ *\/\/ .*$//; s/\\/\\\\/g; s/"/\\"/g; s/^/"/; s/$/\\n"/' "$here/wall.frag"; echo ';'; } > "$tmp/shaders.h"
case "${2:-}" in
try) gcc -O2 -Wall -I"$tmp" -I"$here" "$here"/{try,wall,move}.c -o "$out/try" -lEGL -lGLESv2 -lm; exit;;
web) clang --target=wasm32 -O3 -nostdlib -fno-builtin-memset -mbulk-memory -Wl,--no-entry -Wl,--export=move,--export=move_sources,--export=move_start,--export=move_touch,--export=move_wake,--export=move_step "$here/move.c" -o "$out/move.wasm"; exit;;
esac
# The system's libraries only have to be named for the linker; their functions are found when the library is loaded.
needs=()
for l in libace_napi.z.so libEGL.so libGLESv3.so libnative_window.so libnative_vsync.so libhilog_ndk.z.so libc.so; do
    aarch64-linux-gnu-gcc -shared -nostdlib -x c /dev/null -Wl,-soname,$l -o "$tmp/$l"; needs+=("$tmp/$l"); done
aarch64-linux-gnu-gcc -O2 -fPIC -shared -nostdlib -ffixed-x18 -mno-outline-atomics -fno-stack-protector -U_FORTIFY_SOURCE -DEGL_NO_X11 -D_GNU_SOURCE -Wall -I"$tmp" -I"$here" \
    -isystem /usr/include -Wl,--hash-style=both -Wl,-z,max-page-size=65536 -Wl,--no-as-needed -Wl,-soname,libharborwall.so "$here"/{move,wall,screen}.c "${needs[@]}" -o "$out/libharborwall.so"
