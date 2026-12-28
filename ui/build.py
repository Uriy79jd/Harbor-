#!/usr/bin/env python3
"""Harbor's look for OpenHarmony's home screen and system interface: build.py SYSTEM     (made by system/get_system.sh)

SceneBoard.hap, the home screen, comes only compiled. Our own code, the .ts files in the folders here, is compiled into the same modules.abc beside it
and is started first: it imports the old parts and changes them while they load. Nothing of the old code is edited. A folder with an index.ts is a
part of its own, such as the lock screen: its index.ts exports a function start(), which sceneboard/Main.ts calls.

HARBOR_SDK names the folder of OpenHarmony's SDK 7.0; without it, the one that apps/build.py uses."""
import glob
import json
import os
import struct
import subprocess
import sys
import tempfile
import zipfile
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
SDK = os.path.abspath(os.environ.get("HARBOR_SDK", os.path.expanduser("~/.cache/harbor-sdk")))
APP = "system/app/SceneBoard/SceneBoard.hap"
START = "./ets/MainAbility/MainAbility.ets"
OURS = "./ets/harbor/sceneboard/Main.ets"


def compile_with(old, out, folder):
    """All of our files and the old modules.abc, in one."""
    lines = []
    parts = sorted(os.path.basename(os.path.dirname(p)) for p in glob.glob(f"{HERE}/*/index.ts"))
    with open(f"{folder}/Parts.ts", "w") as f:
        f.write("".join(f"import {{ start as {p} }} from '@normalized:N&&&sceneboard/src/main/ets/harbor/{p}/index&';\n" for p in parts))
        f.write("export const parts: Record<string, () => void> = {" + ", ".join(parts) + "};\n")
    for path in [f"{folder}/Parts.ts"] + sorted(glob.glob(f"{HERE}/*/*.ts")):
        name = "harbor/" + ("sceneboard/Parts" if path.startswith(folder) else os.path.relpath(path, HERE)[:-3])
        lines.append(f"{path};&sceneboard/src/main/ets/{name}&;esm;sceneboard|sceneboard|1.0.0|src/main/ets/{name}.ts;sceneboard;false;ts")
    with open(f"{folder}/info", "w") as f:
        f.write("\n".join(lines + [f"{old};;;;sceneboard;"]) + "\n")
    tool = f"{SDK}/ets/build-tools/ets-loader/bin/ark/build/bin"
    p = subprocess.run([f"{tool}/es2abc", f"@{folder}/info", "--merge-abc", "--module", "--target-api-version=23", "--enable-abc-input", "--enable-annotations",
                        "--output", out], env={**os.environ, "LD_LIBRARY_PATH": tool}, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if p.returncode or not os.path.isfile(out):
        raise SystemExit(f"{p.stdout}\nes2abc ended with {p.returncode}")


def repack(source, out, changed):
    """The package with changed files; what is not compressed stays so and at whole pages. The signature's block is kept for the rights it names."""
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
        f.write(block)
        table, whole = f.tell(), b"".join(heads)
        f.write(whole + struct.pack("<IHHHHIIH", 0x06054B50, 0, 0, len(heads), len(heads), len(whole), table, 0))
    with zipfile.ZipFile(out) as z:
        if z.testzip():
            raise SystemExit(f"{out}: {z.testzip()} is damaged")


def main(system):
    path = os.path.join(system, APP)
    with zipfile.ZipFile(path) as z:
        about, code = z.read("module.json").decode(), z.read("ets/modules.abc")
    if OURS in about:
        raise SystemExit("SceneBoard already has Harbor's look; start from a new system folder")
    if about.count(START) != 1:
        raise SystemExit("SceneBoard starts in another way than expected")
    json.loads(about)
    with tempfile.TemporaryDirectory() as folder:
        with open(f"{folder}/old.abc", "wb") as f:
            f.write(code)
        compile_with(f"{folder}/old.abc", f"{folder}/new.abc", folder)
        with open(f"{folder}/new.abc", "rb") as f:
            code = f.read()
        repack(path, f"{folder}/new.hap", {"module.json": about.replace(START, OURS).encode(), "ets/modules.abc": code})
        os.chmod(f"{folder}/new.hap", 0o644)
        with open(f"{folder}/new.hap", "rb") as f, open(path, "wb") as t:
            t.write(f.read())
    print(f"SceneBoard with Harbor's look, {os.path.getsize(path) >> 20} MB")


if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    main(sys.argv[1])
