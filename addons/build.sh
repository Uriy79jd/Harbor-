#!/bin/bash
# Adds Harbor's own few libraries to the stock system: build.sh SYSTEM (made by system/get_system.sh). Needs gcc-aarch64-linux-gnu.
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
