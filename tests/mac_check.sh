#!/bin/bash
# A quick run on an Apple Silicon Mac, for work in progress.
mkdir -p build/root/data build/root/tmp build/programs
python3 tools/package_system.py files/openharmony build/programs build/mac macos || exit 1
for f in build/mac/*.dylib; do codesign --force --sign - "$f" 2>/dev/null; done
clang -O1 -g -fno-omit-frame-pointer -Wall -Wextra -Werror runtime/*.c runtime/*.S tests/run_all.c -o build/run_all || exit 1
run() {
    echo "-- ${@: -1}"
    build/run_all build/mac/list.txt "$PWD/build/mac/%s.dylib" files/openharmony build/root "$@" > build/out.log 2>&1 &
    local pid=$!
    for _ in $(seq ${limit:-20}); do kill -0 $pid 2>/dev/null || break; sleep 1; done
    kill -9 $pid 2>/dev/null && echo "(stopped)"
    wait $pid 2>/dev/null
    echo "=> $?"
    tail -c ${show:-3500} build/out.log
}
run /system/bin/sh -c '/system/bin/uname; /system/bin/uname; echo after'
run /system/bin/sh -c '(echo inside); (echo again); echo after'
run /system/bin/sh -c 'echo a | sort'
run /system/bin/sort /system/etc/group
run /system/bin/sh -c 'for i in 3 1 2; do echo line $i; done | sort | head -1'
limit=60 show=6000 run boot 25
