#!/bin/bash
# A quick run on an Apple Silicon Mac, for work in progress.
mkdir -p build/root/data build/root/tmp build/programs
python3 tools/package_system.py files/openharmony build/programs build/mac macos || exit 1
for f in build/mac/*.dylib; do codesign --force --sign - "$f" 2>/dev/null; done
clang -DHB_GUARD -O1 -g -fno-omit-frame-pointer -Wall -Wextra -Werror runtime/*.c runtime/*.S tests/run_all.c -o build/run_all || exit 1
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
run /system/bin/sh -c 'echo a | sort'
run /system/bin/sh -c 'echo a | cat'
export MallocScribble=1 MallocGuardEdges=1
run /system/bin/sh -c 'echo a | sort; echo b | sort'
limit=60 show=5000 run boot 25
