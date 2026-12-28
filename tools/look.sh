#!/bin/bash
# Takes pictures of the app in the iPhone simulator: look.sh <Harbor.app> <folder>
set -e
app=$1; out=$2; mkdir -p "$out"
id=$(xcrun simctl list devices available -j | python3 -c "
import json, sys
phones = [d for r, l in sorted(json.load(sys.stdin)['devices'].items()) if 'iOS' in r for d in l if 'iPhone' in d['name']]
print((next((d for d in reversed(phones) if d['name'] in ('iPhone 16', 'iPhone 17')), None) or phones[-1])['udid'])")
xcrun simctl list devices | grep "$id"
xcrun simctl boot "$id" 2>/dev/null || true
xcrun simctl bootstatus "$id" >/dev/null
codesign --force --sign - "$app" 2>/dev/null || true
xcrun simctl install "$id" "$app"
shoot() { # name, seconds, arguments
  local name=$1 wait=$2; shift 2
  xcrun simctl terminate "$id" com.uriy79jd.harbor 2>/dev/null || true
  xcrun simctl launch "$id" com.uriy79jd.harbor "$@" >/dev/null
  sleep "$wait"
  xcrun simctl io "$id" screenshot --type=png "$out/$name.png" >/dev/null 2>&1
  sips -Z 1200 -s format jpeg -s formatOptions 80 "$out/$name.png" --out "$out/$name.jpg" >/dev/null && rm "$out/$name.png"
}
shoot warm 12 --show home --light dusk
shoot home-dusk 5 --show home --light dusk
shoot home-midday 5 --show home --light midday
shoot home-dawn 5 --show home --light dawn
shoot home-night 5 --show home --light night
shoot settings-light 6 --show settings --light dusk --look light
shoot settings-dark 6 --show settings --light night --look dark
shoot display-light 6 --show display --light dusk --look light
shoot motion 6 --show motion --look light
shoot system 6 --show system --look dark
shoot about 6 --show about --look light
shoot panel-dusk 5 --show panel --light dusk
shoot panel-midday 5 --show panel --light midday
shoot half 5 --show half --light dawn
shoot overview 8 --show overview --light dusk --look light
shoot log 6 --show log --look light
shoot terminal 6 --show terminal --look dark
shoot tests 6 --show tests --look light
xcrun simctl terminate "$id" com.uriy79jd.harbor || true
xcrun simctl io "$id" recordVideo --codec h264 -f "$out/tour.mp4" >/dev/null 2>&1 & film=$!
sleep 3
xcrun simctl launch "$id" com.uriy79jd.harbor --show tour --light dusk --look light >/dev/null
sleep 14
kill -INT $film; wait $film || true
ls -la "$out"
ls -t ~/Library/Logs/DiagnosticReports/Harbor*.ips 2>/dev/null | head -3
