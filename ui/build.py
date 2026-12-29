#!/usr/bin/env python3
"""Harbor's look for OpenHarmony's home screen and system interface: build.py SYSTEM     (made by system/get_system.sh)

SceneBoard.hap, the home screen, comes only compiled. Our own code, the .ts files in the folders here, is compiled into the same modules.abc beside it
and is started first: it imports the old parts and changes them while they load. Nothing of the old code is edited. The bar with the three buttons, an app
of its own, gets the folder buttons/ the same way. A folder with an index.ts is a
part of its own, such as the lock screen: its index.ts exports a function start(), which sceneboard/Main.ts calls.

HARBOR_SDK names the folder of OpenHarmony's SDK 7.0; without it, the one that apps/build.py uses."""
import glob
import hashlib
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib

import first_layout
import glass

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "system"))
import sign
from signers import signer

HERE = os.path.dirname(os.path.abspath(__file__))
SDK = os.path.abspath(os.environ.get("HARBOR_SDK", os.path.expanduser("~/.cache/harbor-sdk")))
HOME = "system/app/SceneBoard/SceneBoard.hap"
BUTTONS = "system/app/com.ohos.floatingnavigation/Floatingnavigation.hap"       # the bar with back, home and recent apps


def home_files(folder):
    """What goes into the home screen: name of the record in the .abc, file, and the package it belongs to."""
    parts = sorted(os.path.basename(os.path.dirname(p)) for p in glob.glob(f"{HERE}/*/index.ts"))
    with open(f"{folder}/Parts.ts", "w") as f:
        f.write("".join(f"import {{ start as {p} }} from '@normalized:N&&&sceneboard/src/main/ets/harbor/{p}/index&';\n" for p in parts))
        f.write("export const parts: Record<string, () => void> = {" + ", ".join(parts) + "};\n")
    files = {"sceneboard/Parts": f"{folder}/Parts.ts"}
    check(glob.glob(f"{HERE}/*/*.ts"))
    files.update((os.path.relpath(p, HERE)[:-3], p) for p in sorted(glob.glob(f"{HERE}/*/*.ts")) if not p.startswith(f"{HERE}/buttons/"))
    return [f"{path};&sceneboard/src/main/ets/harbor/{name}&;esm;sceneboard|sceneboard|1.0.0|src/main/ets/harbor/{name}.ts;sceneboard;false;ts" for name, path in files.items()]


def check(files):
    """Our files take names from each other; one that is not there, or is only a type, would keep the whole home screen from starting."""
    for path in files:
        with open(path) as f:
            text = f.read()
        for names, other in re.findall(r"^import (?:lazy )?\{([^}]*)\} from '\./(\w+)'", text, re.M):
            other = os.path.join(os.path.dirname(path), other + ".ts")
            if not os.path.isfile(other):
                continue            # Parts.ts is made here
            with open(other) as f:
                there = set(re.findall(r"^export (?:async )?(?:function|const|let|class|enum) (\w+)", f.read(), re.M))
            missing = {n.strip() for n in names.split(",")} - there
            if missing:
                raise SystemExit(f"{path}: {os.path.basename(other)} has no {', '.join(missing)} (a type needs 'import type')")


def button_files(folder):
    files = {"Main": f"{HERE}/buttons/Main.ts", "Glass": f"{HERE}/sceneboard/Glass.ts"}
    return [f"{path};com.ohos.floatingnavigation/entry/ets/harbor/{name};esm;entry/src/main/ets/harbor/{name}.ts;entry;false;ts" for name, path in files.items()]


def compile_with(old, out, folder, lines, package, level):
    """All of our files and the old modules.abc, in one."""
    with open(f"{folder}/info", "w") as f:
        f.write("\n".join(lines + [f"{old};;;;{package};"]) + "\n")
    tool = f"{SDK}/ets/build-tools/ets-loader/bin/ark/build/bin"
    p = subprocess.run([f"{tool}/es2abc", f"@{folder}/info", "--merge-abc", "--module", f"--target-api-version={level}", "--enable-abc-input", "--enable-annotations",
                        "--output", out], env={**os.environ, "LD_LIBRARY_PATH": tool}, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if p.returncode or not os.path.isfile(out):
        raise SystemExit(f"{p.stdout}\nes2abc ended with {p.returncode}")


def libraries(folder):
    """The home screen's own native libraries: a part with a native/build.sh makes them. Name in the package, and what is in it."""
    for script in sorted(glob.glob(f"{HERE}/*/native/build.sh")):
        subprocess.run(["bash", script, f"{folder}/lib"], check=True)
    return {f"libs/arm64-v8a/{os.path.basename(p)}": open(p, "rb").read() for p in sorted(glob.glob(f"{folder}/lib/*.so"))}


def repack(source, out, changed, added={}):
    """The package with changed files, and added ones, not compressed; what is not compressed stays so and at whole pages. The signature's block is kept for the rights it names."""
    with open(source, "rb") as f:
        raw = f.read()
    with zipfile.ZipFile(source) as z:
        entries, start = z.infolist(), z.start_dir
    last = max(entries, key=lambda e: e.header_offset)
    n, extra = struct.unpack_from("<HH", raw, last.header_offset + 26)
    end = last.header_offset + 30 + n + extra + last.compress_size + (0 if not last.flag_bits & 8 else 16)
    block = raw[end:start]          # the signature
    with open(out, "wb") as f:
        heads = []
        for e in entries:
            n, extra = struct.unpack_from("<HH", raw, e.header_offset + 26)
            begin = e.header_offset + 30 + n + extra
            data, crc, full = raw[begin:begin + e.compress_size], e.CRC, e.file_size
            if e.filename in changed:
                data = changed[e.filename]
                crc, full = zlib.crc32(data), len(data)
                if e.compress_type:
                    c = zlib.compressobj(6, zlib.DEFLATED, -15)
                    data = c.compress(data) + c.flush()
            name = e.filename.encode()
            pad = 0 if e.compress_type else -(f.tell() + 30 + len(name)) % 4096
            offset = f.tell()
            f.write(struct.pack("<IHHHHHIIIHH", 0x04034B50, 20, 0x800, e.compress_type, 0, 0x21, crc, len(data), full, len(name), pad) + name + bytes(pad) + data)
            heads.append(struct.pack("<IHHHHHHIIIHHHHHII", 0x02014B50, 20, 20, 0x800, e.compress_type, 0, 0x21, crc, len(data), full, len(name), 0, 0, 0, 0, 0, offset) + name)
        for name, data in added.items():
            name, offset, crc = name.encode(), f.tell(), zlib.crc32(data)
            pad = -(offset + 30 + len(name)) % 4096
            f.write(struct.pack("<IHHHHHIIIHH", 0x04034B50, 20, 0x800, 0, 0, 0x21, crc, len(data), len(data), len(name), pad) + name + bytes(pad) + data)
            heads.append(struct.pack("<IHHHHHHIIIHHHHHII", 0x02014B50, 20, 20, 0x800, 0, 0, 0x21, crc, len(data), len(data), len(name), 0, 0, 0, 0, 0, offset) + name)
        f.write(block)
        table, whole = f.tell(), b"".join(heads)
        f.write(whole + struct.pack("<IHHHHIIH", 0x06054B50, 0, 0, len(heads), len(heads), len(whole), table, 0))
    with zipfile.ZipFile(out) as z:
        if z.testzip():
            raise SystemExit(f"{out}: {z.testzip()} is damaged")


def change(path, start, ours, files, package, level, more=lambda folder: {}):
    with zipfile.ZipFile(path) as z:
        about, code = z.read("module.json").decode(), z.read("ets/modules.abc")
    if ours in about:
        raise SystemExit(f"{path} already has Harbor's look; start from a new system folder")
    if about.count(start) != 1:
        raise SystemExit(f"{path} starts in another way than expected")
    with tempfile.TemporaryDirectory() as folder:
        with open(f"{folder}/old.abc", "wb") as f:
            f.write(code)
        compile_with(f"{folder}/old.abc", f"{folder}/new.abc", folder, files(folder), package, level)
        with open(f"{folder}/new.abc", "rb") as f:
            code = f.read()
        about = json.loads(about.replace(start, ours))
        about["module"]["buildHash"] = hashlib.sha256(code).hexdigest()         # a phone that has the app already sees by this that it is another
        repack(path, f"{folder}/new.hap", {"module.json": json.dumps(about).encode(), "ets/modules.abc": code}, more(folder))
        with open(f"{folder}/new.hap", "rb") as f, open(path, "wb") as t:
            t.write(f.read())
    print(f"{os.path.basename(path)} with Harbor's look, {os.path.getsize(path) >> 10} KB")


def tools(system):
    """The apps in the first layout's folder that the stock image carries but does not install: a clock, a voice recorder, videos, tips."""
    lists = f"{system}/system/etc/app"
    with open(f"{lists}/install_list.json") as f:
        installed = json.load(f)
    with open(f"{lists}/install_list_capability.json") as f:
        rights = json.load(f)
    there = {e["app_dir"] for e in installed["install_list"]}
    for name in ("ohos.samples.clock", "com.ohos.soundrecorder", "com.ohos.players", "com.ohos.tips"):
        if os.path.isdir(f"{system}/system/app/{name}") and f"/system/app/{name}" not in there:
            installed["install_list"].append({"app_dir": f"/system/app/{name}", "removable": True})
    for hap in glob.glob(f"{system}/system/app/ohos.samples.clock/*.hap"):          # it is refused without this one
        rights["install_list"] = [e for e in rights["install_list"] if e["bundleName"] != "com.ohos.clock"]
        rights["install_list"].append({"bundleName": "com.ohos.clock", "app_signature": [signer(hap)], "allowAppUsePrivilegeExtension": True})
    for name, what in (("install_list.json", installed), ("install_list_capability.json", rights)):
        os.remove(f"{lists}/{name}")                                                # not through a link to another copy of the system
        with open(f"{lists}/{name}", "w") as f:
            json.dump(what, f, indent=4)


def main(system):
    sign.get_sdk()
    glass.main(system)
    tools(system)
    for script in sorted(glob.glob(f"{HERE}/*/install.sh")):
        subprocess.run(["bash", script, system], check=True)
    first_layout.write(f"{system}/system/etc/hw_launcher_default_workspace.json")
    change(f"{system}/{HOME}", "./ets/MainAbility/MainAbility.ets", "./ets/harbor/sceneboard/Main.ets", home_files, "sceneboard", 23, libraries)
    change(f"{system}/{BUTTONS}", "./ets/application/FloatingNavAbilityStage.ets", "./ets/harbor/Main.ets", button_files, "entry", 20)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    main(sys.argv[1])
