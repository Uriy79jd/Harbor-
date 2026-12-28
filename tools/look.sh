#!/bin/bash
# Runs the checks and takes pictures of Harbor OS in the iPhone simulator: look.sh <Harbor.app> <folder>
app=$1; out=$2; mkdir -p "$out"
me=com.uriy79jd.harbor
id=$(xcrun simctl list devices available -j | python3 -c "
import json, sys
phones = [d for r, l in sorted(json.load(sys.stdin)['devices'].items()) if 'iOS' in r for d in l if 'iPhone' in d['name']]
print((next((d for d in reversed(phones) if d['name'] in ('iPhone 16', 'iPhone 17')), None) or phones[-1])['udid'])")
xcrun simctl list devices | grep "$id"
xcrun simctl boot "$id" 2>/dev/null; xcrun simctl bootstatus "$id" >/dev/null
xcrun simctl install "$id" "$app" || exit 1
papers=$(xcrun simctl get_app_container "$id" $me data)/Documents
shoot() { # name, seconds, arguments
  xcrun simctl terminate "$id" $me 2>/dev/null
  xcrun simctl launch "$id" $me "${@:3}" >/dev/null
  sleep "$2"
  xcrun simctl io "$id" screenshot --type=png "$out/$1.png" >/dev/null 2>&1
  sips -Z 1200 -s format jpeg -s formatOptions 80 "$out/$1.png" --out "$out/$1.jpg" >/dev/null && rm "$out/$1.png"
  cp "$papers/harbor-boot.txt" "$out/$1.txt" 2>/dev/null
  cp "$papers/harbor-crash.txt" "$out/$1-crash.txt" 2>/dev/null
}
shoot boot 4 --autorun
sleep 50
xcrun simctl io "$id" screenshot --type=jpeg "$out/home.jpg" >/dev/null 2>&1
cp "$papers/harbor-report.txt" "$out/"; cp "$papers/harbor-boot.txt" "$out/home.txt"
shoot settings 30 --demo page0
shoot panel 30 --demo panel
shoot system 30 --demo page7
for f in $(ls -t ~/Library/Logs/DiagnosticReports/Harbor*.ips 2>/dev/null | head -2); do python3 tools/crash_summary.py "$f" | tee -a "$out/crash.txt"; done
grep -h "harbor_home\|OpenGLWrapper" "$out/home.txt" | head -20
cat "$papers/harbor-report.txt"
grep -q "RESULT: 11 of 11" "$papers/harbor-report.txt"
