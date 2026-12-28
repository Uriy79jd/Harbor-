#!/bin/bash
# Puts our graphics driver in the place of Mesa: build.sh SYSTEM (made by system/get_system.sh). Only for iOS; elsewhere Mesa draws on the processor.
# Needs gcc-aarch64-linux-gnu and the headers of EGL (libegl-dev).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); system=$1; to=$system/vendor/lib64/chipsetsdk
cc="aarch64-linux-gnu-gcc -O2 -fPIC -shared -nostdlib -ffixed-x18 -mno-outline-atomics -fno-stack-protector -U_FORTIFY_SOURCE -DEGL_EGLEXT_PROTOTYPES -DEGL_NO_PLATFORM_SPECIFIC_TYPES -Wall -Wl,--hash-style=both -Wl,-z,max-page-size=65536 -Wl,--allow-shlib-undefined"
[ -f "$to/libgallium_dri.so" ] || { echo "no Mesa there"; exit 1; }
libc=$system/system/lib/ld-musl-aarch64.so.1; surface=$(find "$system/system/lib64" -name libsurface.z.so | head -1)
$cc -Wl,-soname,libGLESv2_impl.so -o "$to/libGLESv2.so.2.0.0" "$here/driver.S"
$cc -Wl,-soname,libEGL_impl.so -o "$to/libEGL.so.1.0.0" "$here/driver.c" "$to/libGLESv2.so.2.0.0" "$surface" "$libc"
echo 'int harbor_no_gles1;' | $cc -Wl,-soname,libGLESv1_impl.so -o "$to/libGLESv1_CM.so.1.1.0" -x c -
rm "$to/libgallium_dri.so"
sed -i.old '/libgallium_dri.so$/d' "$system/links.txt" && rm "$system/links.txt.old"
