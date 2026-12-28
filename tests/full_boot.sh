#!/bin/bash
# Boots the whole system on an Apple Silicon Mac: every service of the image, not a choice of them. Logs go to build/log.
set -o pipefail
mkdir -p build/root/data build/root/tmp build/log
python3 tools/package_system.py files build/programs build/mac macos || exit 1
ls build/mac/*.dylib | xargs -n 60 -P 4 codesign --force --sign - 2>/dev/null
clang -O2 -g -fno-omit-frame-pointer -Wall -Wextra -Werror runtime/*.c runtime/*.S tests/run_all.c -o build/run_all || exit 1
go() { # name, seconds allowed, arguments
    local name=$1 limit=$2; shift 2
    build/run_all build/mac/list.txt "$PWD/build/mac/%s.dylib" files build/root "$@" > "build/log/$name.txt" 2>&1 &
    local pid=$!
    for _ in $(seq "$limit"); do kill -0 $pid 2>/dev/null || break; sleep 1; done
    if kill -0 $pid 2>/dev/null; then sample $pid 3 -file "build/log/$name-stuck.txt" >/dev/null 2>&1; kill -9 $pid; echo "(stopped)" >> "build/log/$name.txt"; fi
    wait $pid; local r=$?
    echo "=> $name: $r" | tee -a build/log/results.txt
}
go tasks 60
go boot 260 boot ${BOOT_SECONDS:-60}
for f in $(ls -t ~/Library/Logs/DiagnosticReports/run_all*.ips 2>/dev/null | head -2); do python3 tools/crash_summary.py "$f" >> build/log/crash.txt; done
grep -a "== after\|crashed\|ended with\|ended by" build/log/boot.txt | cut -c1-200 | head -150
