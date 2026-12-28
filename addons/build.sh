#!/bin/bash
# Adds Harbor's own few libraries to the stock system: build.sh SYSTEM (made by system/get_system.sh). Needs gcc-aarch64-linux-gnu.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); to=$1/system/lib64/appspawn/common
[ -d "$to" ] || { echo "no appspawn there"; exit 1; }
aarch64-linux-gnu-gcc -O2 -fPIC -shared -nostdlib -ffixed-x18 -fno-stack-protector -Wall -Wl,--hash-style=both -Wl,-z,max-page-size=65536 \
    -Wl,-soname,libharbor_coldstart.z.so -o "$to/libharbor_coldstart.z.so" "$here/coldstart.c"
