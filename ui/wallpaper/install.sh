#!/bin/bash
# Harbor's wallpapers, put into the stock system: install.sh SYSTEM. The code goes into the home screen's package with ui/build.py, which calls this.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); to=${1:?which system}/system/etc/harbor/wallpapers
rm -rf "$to"; mkdir -p "$to"; cp -r "$here"/files/* "$to/"
find "$to" -type d -exec chmod 755 {} +; find "$to" -type f -exec chmod 644 {} +
