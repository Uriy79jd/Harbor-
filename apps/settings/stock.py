#!/usr/bin/env python3
"""Puts Harbor's Settings in front of the stock one: stock.py SYSTEM HAP      SYSTEM is what system/get_system.sh made, HAP is ours (apps/build.py)

Both are parts of the same app, com.ohos.settings. Ours is its entry and answers to the name that the home screen, the control center and other apps
ask for. The stock part stays for its dialogs and services and for the pages that are not remade, which ours opens as StockAbility. To let it step
back, its description (module.json) is changed, so it has to be signed again; ours and it are signed alike, as one app must be."""
import json
import os
import shutil
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
import build

MAIN, STOCK = "com.ohos.settings.MainAbility", "com.ohos.settings.StockAbility"


def change(module):
    m = module["module"]
    m["type"], m["mainElement"] = "feature", STOCK
    main, = [a for a in m["abilities"] if a["name"] == MAIN]
    main["name"] = STOCK
    main["skills"] = []                                         # no second icon, and no links: they reach ours
    main["metadata"] = [x for x in main.get("metadata", []) if x["name"] != "ohos.ability.shortcuts"]
    for p in m["requestPermissions"]:
        if "usedScene" in p:
            p["usedScene"]["abilities"] = [STOCK if a == MAIN else a for a in p["usedScene"].get("abilities", [])]


def rewrite(old, new):
    with zipfile.ZipFile(old) as a, zipfile.ZipFile(new, "w") as b:
        for i in a.infolist():
            raw = a.read(i)
            if i.filename == "module.json":
                module = json.loads(raw)
                if module["module"]["type"] != "entry":
                    raise SystemExit(f"{old} is changed already")
                change(module)
                raw = json.dumps(module, separators=(",", ":")).encode()
            elif i.filename == "pack.info":
                pack = json.loads(raw)
                for m in pack["summary"]["modules"]:
                    m["mainAbility"], m["distro"]["moduleType"] = STOCK, "feature"
                    for x in m["abilities"]:
                        x["name"] = STOCK if x["name"] == MAIN else x["name"]
                for p in pack["packages"]:
                    p["moduleType"] = "feature"
                raw = json.dumps(pack).encode()
            to = zipfile.ZipInfo(i.filename, i.date_time)
            to.compress_type, to.external_attr = i.compress_type, i.external_attr
            if not i.compress_type:                             # programs and code are used in place, from a page of their own
                size = 4096 if i.filename.endswith((".so", ".abc", ".an")) else 4
                to.extra = b""
                at = b.fp.tell() + 30 + len(i.filename.encode())
                gap = -at % size
                if gap and gap < 4:
                    gap += size
                if gap:
                    to.extra = b"\xff\xff" + (gap - 4).to_bytes(2, "little") + bytes(gap - 4)
            b.writestr(to, raw)


def main(system, ours):
    build.get_sdk()
    folder = f"{system}/system/app/com.ohos.settings"
    with tempfile.TemporaryDirectory() as tmp:
        rewrite(f"{folder}/Settings.hap", f"{tmp}/plain.hap")
        build.sign(f"{tmp}/plain.hap", f"{tmp}/Settings.hap", "com.ohos.settings", **json.load(open(f"{HERE}/app.json"))["sign"])
        shutil.copyfile(f"{tmp}/Settings.hap", f"{folder}/Settings.hap")
    shutil.copyfile(ours, f"{folder}/HarborSettings.hap")


if __name__ == "__main__":
    main(*sys.argv[1:])
