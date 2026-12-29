#!/usr/bin/env python3
"""Puts Harbor's own apps into the stock system: install.py SYSTEM HAPS [NAME ...]

SYSTEM is what system/get_system.sh made, HAPS the folder with what build.py made; apps/list says where each app goes. With names, only those."""
import glob
import json
import os
import shutil
import subprocess
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, f"{HERE}/../system")
from signers import signer                                          # noqa: E402


def apps():
    """name, folder, stock folders to leave out: of every app on the list"""
    with open(f"{HERE}/list") as f:
        lines = [line.split("#")[0].split() for line in f]
    return [(words[0], words[1], words[2:]) for words in lines if words]


def main(system, haps, *only):
    etc, folders = f"{system}/system/etc/app", f"{system}/system/app"
    with open(f"{etc}/install_list.json") as f:
        installed = json.load(f)
    with open(f"{etc}/install_list_capability.json") as f:
        rights = json.load(f)
    with open(f"{etc}/install_list_permissions.json") as f:
        granted = json.load(f)
    for name, folder, stock in apps():
        if only and name not in only:
            continue
        hap = f"{haps}/{name}.hap"
        beside = os.path.isfile(f"{HERE}/{name}/stock.py")          # the stock app stays, changed by this, and ours becomes a part of it
        if beside:
            subprocess.run([sys.executable, f"{HERE}/{name}/stock.py", f"{folders}/{folder}"], check=True)
        for package in [s for s in stock if s.endswith(".hap")]:    # only a part of a stock app
            os.remove(f"{folders}/{package}")
            stock.remove(package)
        names = [os.path.basename(p) for p in glob.glob(f"{folders}/{folder}/*.hap")]
        file = f"Harbor-{name}.hap" if beside else names[0] if len(names) == 1 else f"{name}.hap"   # the stock file's name: after an update OpenHarmony reads an app's name and icon from the path it knew
        for old in (folder, *stock):
            for package in [] if beside and old == folder else glob.glob(f"{folders}/{old}/*.h[as]p"):
                os.remove(package)
            if old != folder and os.path.isdir(f"{folders}/{old}"):
                shutil.rmtree(f"{folders}/{old}")
        installed["install_list"] = [e for e in installed["install_list"] if os.path.basename(e["app_dir"]) not in (folder, *stock)]
        installed["install_list"].append({"app_dir": f"/system/app/{folder}", "removable": False})
        os.makedirs(f"{folders}/{folder}", exist_ok=True)
        shutil.copyfile(hap, f"{folders}/{folder}/{file}")
        with zipfile.ZipFile(hap) as z:
            bundle = json.loads(z.read("module.json"))["app"]["bundleName"]
        for e in rights["install_list"]:                            # rights of a stock app go to ours of the same name only if its signer is listed
            if e["bundleName"] == bundle and signer(hap) not in e["app_signature"]:
                e["app_signature"].append(signer(hap))
        with open(f"{HERE}/{name}/app.json") as f:                  # what the app may do without asking, as the stock app before it
            free = json.load(f).get("granted", [])
        if free:
            granted[:] = [e for e in granted if e["bundleName"] != bundle]
            granted.append({"bundleName": bundle, "app_signature": [signer(hap)], "permissions": [{"name": p, "userCancellable": True} for p in free]})
        print(f"{bundle} in /system/app/{folder}")
    for path, what in ((f"{etc}/install_list.json", installed), (f"{etc}/install_list_capability.json", rights), (f"{etc}/install_list_permissions.json", granted)):
        os.remove(path)                                             # not through a link to another copy of the system
        with open(path, "w") as f:
            json.dump(what, f, indent=4)


if __name__ == "__main__":
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    main(*sys.argv[1:])
