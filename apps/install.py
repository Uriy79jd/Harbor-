#!/usr/bin/env python3
"""Puts Harbor's own apps into the stock system: install.py SYSTEM HAPS [NAME ...]

SYSTEM is what system/get_system.sh made, HAPS the folder with what build.py made; apps/list says where each app goes. With names, only those."""
import glob
import json
import os
import shutil
import sys
import tempfile
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, f"{HERE}/../system"]
import build                                                        # noqa: E402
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
        allowed = json.load(f)
    for name, folder, stock in apps():
        if only and name not in only:
            continue
        hap, kept = f"{haps}/{name}.hap", [s[1:] for s in stock if s[0] == "+"]
        stock = [s for s in stock if s[0] != "+"]
        with open(f"{HERE}/{name}/app.json") as f:
            about = json.load(f)
        for package in kept:
            with tempfile.TemporaryDirectory() as tmp:
                build.sign(f"{folders}/{folder}/{package}", f"{tmp}/{package}", about["app"]["bundleName"], **about.get("sign", {}))
                os.remove(f"{folders}/{folder}/{package}")
                shutil.move(f"{tmp}/{package}", f"{folders}/{folder}/{package}")
        for old in (folder, *stock):
            for package in glob.glob(f"{folders}/{old}/*.h[as]p"):
                if os.path.basename(package) not in kept:
                    os.remove(package)
            if old != folder and os.path.isdir(f"{folders}/{old}"):
                shutil.rmtree(f"{folders}/{old}")
        installed["install_list"] = [e for e in installed["install_list"] if os.path.basename(e["app_dir"]) not in (folder, *stock)]
        installed["install_list"].append({"app_dir": f"/system/app/{folder}", "removable": False})
        os.makedirs(f"{folders}/{folder}", exist_ok=True)
        shutil.copyfile(hap, f"{folders}/{folder}/{name}.hap")
        with zipfile.ZipFile(hap) as z:
            bundle = json.loads(z.read("module.json"))["app"]["bundleName"]
        for e in rights["install_list"] + allowed:                  # rights of a stock app go to ours of the same name only if its signer is listed
            if e["bundleName"] == bundle and signer(hap) not in e["app_signature"]:
                e["app_signature"].append(signer(hap))
        print(f"{bundle} in /system/app/{folder}")
    for path, what in ((f"{etc}/install_list.json", installed), (f"{etc}/install_list_capability.json", rights), (f"{etc}/install_list_permissions.json", allowed)):
        os.remove(path)                                             # not through a link to another copy of the system
        with open(path, "w") as f:
            json.dump(what, f, indent=4)


if __name__ == "__main__":
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    main(*sys.argv[1:])
