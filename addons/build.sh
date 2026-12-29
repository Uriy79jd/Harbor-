#!/bin/bash
# Adds Harbor's own few libraries to the stock system: build.sh SYSTEM (made by system/get_system.sh). Needs g++-aarch64-linux-gnu and git.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); to=$1/system/lib64 vendor=$1/vendor/lib64
[ -d "$to/appspawn/common" ] || { echo "no appspawn there"; exit 1; }
library() {     # SOURCE FILE
    aarch64-linux-gnu-gcc -O2 -fPIC -shared -nostdlib -ffixed-x18 -mno-outline-atomics -fno-stack-protector -Wall -Wl,--hash-style=both -Wl,-z,max-page-size=65536 \
        -Wl,-soname,"$(basename "$2")" -o "$2" "$here/$1"
}
library coldstart.c "$to/appspawn/common/libharbor_coldstart.z.so"
library safemode.c "$to/platformsdk/libdsmm_innersdk.z.so"
library encoder.c "$to/libavcenc_ohos.z.so"
library chip.c "$vendor/libbt_vendor.z.so"

# The H.264 encoder: OpenH264 (BSD licence), one fixed version of it, with a few lines around it. The C++ library's own parts are not used but for
# new and delete, which are the system's.
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
commit=652bdb7719f30b52b08e506645a7322ff1b2cc6f          # v2.6.0
git -c advice.detachedHead=false -c init.defaultBranch=main init -q "$work/src"
git -C "$work/src" fetch -q --depth 1 https://github.com/cisco/openh264.git "$commit"
git -C "$work/src" checkout -q FETCH_HEAD
( cd "$work/src/codec"
  for f in $(find common/src encoder/core/src encoder/plus/src processing/src -name '*.cpp' ! -name DllEntry.cpp) $(find common/arm64 encoder/core/arm64 processing/src/arm64 -name '*.S') "$here/avcenc.cpp"; do echo "$f"; done |
  xargs -P "$(nproc)" -I{} sh -c 'aarch64-linux-gnu-g++ -c -O2 -fPIC -ffixed-x18 -mno-outline-atomics -fno-stack-protector -U_FORTIFY_SOURCE -fno-exceptions -fno-rtti -fno-threadsafe-statics -fvisibility=hidden \
      -DHAVE_NEON_AARCH64 -DNDEBUG -w -Iapi/wels -Icommon/inc -Icommon/arm64 -Iencoder/core/inc -Iencoder/plus/inc -Iprocessing/interface -Iprocessing/src/common -Iprocessing/src/adaptivequantization \
      -Iprocessing/src/downsample -Iprocessing/src/scrolldetection -Iprocessing/src/vaacalc -o "'"$work"'/$(echo {} | tr / _).o" {}' )
for n in libc++.so libc.so; do aarch64-linux-gnu-gcc -shared -nostdlib -Wl,-soname,$n -o "$work/$n" -x c /dev/null; done     # only for their names
aarch64-linux-gnu-g++ -shared -nostdlib -Wl,--hash-style=both -Wl,-z,max-page-size=65536 -Wl,-soname,libavcenc_ohos.z.so -Wl,--no-as-needed \
    -o "$to/libavcenc_ohos.z.so" "$work"/*.o "$work/libc++.so" "$work/libc.so" -lgcc
