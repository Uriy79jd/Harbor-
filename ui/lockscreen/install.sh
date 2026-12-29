#!/bin/bash
# Harbor's lock screen, put into the stock system: install.sh SYSTEM
# OpenHarmony's own lock screen shows what the theme in use says: clock, colors, widgets (config.json here). lockscreen.sh lays that theme out at
# the first start. The widgets themselves are apps: apps/lockwidgets and the weather app.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); s=${1:?which system}/system
python3 -c 'import json, sys; json.load(open(sys.argv[1]))' "$here/config.json"
mkdir -p "$s/etc/harbor"
cp "${CONFIG:-$here/config.json}" "$s/etc/harbor/lockscreen.json"
cp "$here/manifest.json" "$s/etc/harbor/lockscreen_manifest.json"
cp "$here/lockscreen.sh" "$s/etc/harbor/lockscreen.sh"
mode=$(stat -c %a "$s/etc/init"); chmod u+w "$s/etc/init"           # the image has it without the right to write
cp "$here/harbor_lockscreen.cfg" "$s/etc/init/harbor_lockscreen.cfg"
chmod "$mode" "$s/etc/init"
