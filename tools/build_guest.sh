#!/bin/bash
# Build every program in guest/ with the HarmonyOS/OpenHarmony SDK. OHOS_SDK_NATIVE is the SDK's "native" folder.
set -euo pipefail
cd "$(dirname "$0")/.."
out=${1:-build/programs}
obj=$(mktemp -d)
sdk=${OHOS_SDK_NATIVE:?set OHOS_SDK_NATIVE to the native folder of the SDK}
label="OpenHarmony SDK $(jq -r '.version + " (API " + (.apiVersion|tostring) + ")"' "$sdk/oh-uni-package.json")"
cc=("$sdk/llvm/bin/clang" --target=aarch64-linux-ohos --sysroot="$sdk/sysroot" -O2 -fPIE -D_GNU_SOURCE)
libc=$(find "$sdk/sysroot/usr/lib/aarch64-linux-ohos" -maxdepth 1 -name libc.a)
builtins=$(find "$sdk/llvm/lib" -path '*aarch64-linux-ohos*' -name 'libclang_rt.builtins.a' | head -1)
if [ -z "$libc" ] || [ -z "$builtins" ]; then
    echo "The SDK has no static C library or compiler support library"; find "$sdk" -name 'libc.a' -o -name 'libclang_rt.builtins*'; exit 1
fi
mkdir -p "$out"
"${cc[@]}" -fno-stack-protector -c guest/start.c -o "$obj/start.o"
for src in guest/*.c; do
    p=$(basename "$src" .c)
    [ "$p" = start ] && continue
    "${cc[@]}" -DHB_SDK="\"$label\"" -c "$src" -o "$obj/$p.o"
    "$sdk/llvm/bin/ld.lld" -static -pie --no-dynamic-linker -z max-page-size=16384 -z separate-loadable-segments --pack-dyn-relocs=none \
        -o "$out/$p.elf" "$obj/start.o" "$obj/$p.o" --start-group "$libc" "$builtins" --end-group
    if "$sdk/llvm/bin/llvm-objdump" -d "$out/$p.elf" | grep -E '[[:space:],\[][xw]18([^0-9]|$)' > "$obj/x18"; then
        echo "$p uses x18, which iOS clears; the converter does not handle that yet"; exit 1
    fi
done

# The graphics driver, and the home program: ordinary OpenHarmony libraries and an ordinary program, loaded by OpenHarmony's own linker.
link=(-fuse-ld=lld -nostdlib++ -Wl,-z,max-page-size=16384 -Wl,-z,separate-loadable-segments -Wl,--pack-dyn-relocs=none)
shared=("$sdk/llvm/bin/clang" --target=aarch64-linux-ohos --sysroot="$sdk/sysroot" -O2 -fPIC -fvisibility=hidden -D_GNU_SOURCE -Iguest/include -Wall -shared "${link[@]}")
"${shared[@]}" -Wl,-soname,libGLESv3_impl.so guest/driver/gles.c -o "$out/libGLESv3_impl.so"
"${shared[@]}" -Wl,-soname,libGLESv2_impl.so guest/driver/gles.c -o "$out/libGLESv2_impl.so"
"${shared[@]}" -Wl,-soname,libGLESv1_impl.so guest/driver/gles.c -o "$out/libGLESv1_impl.so"
"${shared[@]}" -Wl,-soname,libEGL_impl.so guest/driver/egl.c "$out/libGLESv3_impl.so" -o "$out/libEGL_impl.so"
"$sdk/llvm/bin/clang++" --target=aarch64-linux-ohos --sysroot="$sdk/sysroot" -std=c++17 -O2 -fPIE -pie -fno-exceptions -fno-rtti -fno-threadsafe-statics -D_GNU_SOURCE \
    -Iguest/include -Ihome -Wall "${link[@]}" home/*.cpp -lEGL -lGLESv3 -o "$out/home.elf"
for f in "$out"/*.so "$out/home.elf"; do
    if "$sdk/llvm/bin/llvm-objdump" -d "$f" | grep -E '[[:space:],\[][xw]18([^0-9]|$)' > "$obj/x18"; then
        echo "$f uses x18, which iOS clears"; head -3 "$obj/x18"; exit 1
    fi
done
"$sdk/llvm/bin/llvm-readelf" -d "$out/home.elf" "$out/libEGL_impl.so" | grep -E "NEEDED|SONAME|File"
echo "$label"; ls -l "$out"
