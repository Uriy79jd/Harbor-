#!/bin/bash
# Convert every program and put it into a built Harbor.app as a framework. Usage: package_programs.sh folder Harbor.app ios|ios-simulator
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
for elf in "$1"/*.elf; do
    p=$(basename "$elf" .elf)
    n=HOS_$p
    fw=$2/Frameworks/$n.framework
    mkdir -p "$fw"
    python3 "$here/elf2dylib.py" "$elf" "$fw/$n" --name "$n" --platform "$3"
    cat > "$fw/Info.plist" <<P
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>$n</string>
<key>CFBundleIdentifier</key><string>com.uriy79jd.harbor.$p</string>
<key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
<key>CFBundleName</key><string>$n</string>
<key>CFBundlePackageType</key><string>FMWK</string>
<key>CFBundleShortVersionString</key><string>0.1</string>
<key>CFBundleVersion</key><string>1</string>
<key>MinimumOSVersion</key><string>17.0</string>
</dict></plist>
P
done
