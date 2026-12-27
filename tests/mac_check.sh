#!/bin/bash
# A quick run on an Apple Silicon Mac, for work in progress.
mkdir -p build/root/data build/root/tmp build/programs
python3 tools/package_system.py files/openharmony build/programs build/mac macos || exit 1
for f in build/mac/*.dylib; do codesign --force --sign - "$f" 2>/dev/null; done
clang -O1 -g -fno-omit-frame-pointer -Wall -Wextra -Werror runtime/*.c runtime/*.S tests/run_all.c -o build/run_all || exit 1
run() { perl -e 'alarm 40; exec @ARGV' build/run_all build/mac/list.txt "$PWD/build/mac/%s.dylib" files/openharmony build/root "$@"; echo "=> $?"; }
run /system/bin/sh -c '/system/bin/uname; echo after'
run /system/bin/sh -c '(echo inside); echo after'
run /system/bin/sh -c '(cd /system/etc; pwd); echo after'
run /system/bin/sh -c 'echo a | sort'
run /system/bin/sh -c 'for i in 3 1 2; do echo line $i; done | sort | head -1'
run /system/bin/sh -c 'n=$(ls /system/bin | wc -l); echo $n'
run boot 30 | tail -60
