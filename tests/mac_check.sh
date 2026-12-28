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
run /system/bin/sh -c 'echo a | sort'
run /system/bin/sh -c 'for i in 3 1 2; do echo line $i; done | sort | head -1; n=$(ls /system/bin | wc -l); echo $n; (cd /system/etc; pwd); echo $((6*7))'
for i in $(seq 20); do run /system/bin/sh -c 'for i in 3 1 2; do echo line $i; done | sort | head -1' > /tmp/one; grep -q "=> 0" /tmp/one || cat /tmp/one; done; echo "20 more done"
limit=140 show=100 run boot 40
grep -v "le_epoll\|HISYSEVENT\|HitraceMeter" build/out.log | grep "^.harbor\|== after\|^ *[0-9]* *[0-9]* \|CRASH" | head -150
