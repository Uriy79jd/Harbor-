#!/usr/bin/env python3
"""Turn a stock OpenHarmony system into what the app carries: pack.py [--linux] SYSTEM OUT

SYSTEM has system/, vendor/ and links.txt (system/get_system.sh). OUT gets:

    packN.dylib   the code of all programs and libraries, one after the other. A few large files instead of 3,300, because iOS checks and
                  opens each one. With --linux: plain files, to try the kernel on an ordinary Linux machine.
    data.bin      how each one's own data starts out
    index         what is where, a line each:  P path pack code_at code_size data_at data_size span entry   for a program,
                  L path target   for a link,   F path size mode   for another file,   D path   for a folder,
                  I package at size mark program   for a library inside an app package: where it lies in the package (0 if it is
                  compressed there, then the system unpacks it before use) and how to recognise it. Its program is named package!/name.
    files/        everything that is not a program, untouched
"""
import glob, json
import hashlib
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile
from concurrent.futures import ProcessPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import image
import x18

PAGE = image.PAGE
MOST = 240 << 20                    # of one pack: a jump inside an image never leaves it, and signing stays quick
EIGHT = struct.pack("<II", 8 << 20, 8192)
STUBS = "arkcompiler/stub.an"       # ArkCompiler's own ready-made machine code, which is not for the dynamic linker


def convert(job):
    path, target = job
    with open(path, "rb") as f:
        raw = f.read()
    if path.endswith(STUBS):
        shsize, shnum = struct.unpack_from("<HH", raw, 58)
        shoff, = struct.unpack_from("<Q", raw, 40)
        text = []
        for i in range(shnum):
            _, _, flags, _, at, size = struct.unpack_from("<IIQQQQ", raw, shoff + shsize * i)
            if flags & 4:
                text.append((at, at + (size & ~3)))
        code, changed = x18.rewrite(raw + bytes(-len(raw) % 16), text, target)
        print(f"{path}: {changed} uses of x18 replaced, {len(code) - len(raw)} bytes more")
        code += bytes(-len(code) % PAGE)
        size = len(code)
        if b"\x01\x00\x00\xd4" in code:
            for i in range(0, len(code), 4):
                if code[i:i + 4] == b"\x01\x00\x00\xd4":
                    raise image.Unsupported(f"{path}: a kernel call in ready-made code")
        return code, b"", size, 0
    if not image.is_program(raw[:20]):
        return None
    if path.endswith("/ld-musl-aarch64.so.1"):
        # All programs share the addresses an iPhone gives one app, and most of their threads never touch most of the 8 MB they get if they ask
        # for nothing. They get 1 MB, twice what iOS gives. The number stands before the default size of the guard below a stack.
        if raw.count(EIGHT) != 1:
            raise SystemExit(f"{path}: where is the usual stack size?")
        raw = raw.replace(EIGHT, struct.pack("<II", 1 << 20, 8192))
    try:
        i = image.Image(raw, target)
    except image.Unsupported as e:
        return str(e)
    return i.code_bytes, i.data_bytes, i.span, i.entry


def is_elf(path):
    with open(path, "rb") as f:
        return f.read(4) == b"\x7fELF"


def dylib(name, size):
    """The front page of a library that is nothing but code, and what follows the code. codesign adds the signature itself."""
    def text(s, n):
        return s.encode().ljust(n, b"\0")

    def command(kind, body):
        body += bytes(-len(body) % 8)
        return struct.pack("<II", kind, 8 + len(body)) + body

    ident = f"@rpath/{name}"
    end = PAGE + size
    exports = bytes(8)
    symbol = struct.pack("<IBBHQ", 1, 0x0F, 1, 0, PAGE)     # one name, so that every tool takes it for an ordinary library
    strings = b"\0_" + name.split(".")[0].encode() + b"\0"
    strings += bytes(-len(strings) % 8)
    link = exports + symbol + strings
    segment = struct.pack("<16sQQQQiiII", text("__TEXT", 16), 0, end, 0, end, 5, 5, 1, 0) + \
        struct.pack("<16s16sQQIIIIIIII", text("__text", 16), text("__TEXT", 16), PAGE, size, PAGE, 14, 0, 0, 0x80000400, 0, 0, 0)
    commands = [
        command(0x19, segment),
        command(0x19, struct.pack("<16sQQQQiiII", text("__LINKEDIT", 16), end, image.up(len(link)), end, len(link), 1, 1, 0, 0)),
        command(0x0D, struct.pack("<IIII", 24, 1, 0x10000, 0x10000) + text(ident, len(ident) + 1)),
        command(0x80000022, struct.pack("<10I", 0, 0, 0, 0, 0, 0, 0, 0, end, 8)),
        command(0x02, struct.pack("<4I", end + 8, 1, end + 24, len(strings))),
        command(0x0B, struct.pack("<18I", 0, 0, 0, 1, 1, *[0] * 13)),
        command(0x1B, hashlib.md5(f"{name} {size}".encode()).digest()),
        command(0x32, struct.pack("<IIII", int(os.environ.get("HARBOR_PLATFORM", "2")), 0x110000, 0x1A0000, 0)),
        command(0x0C, struct.pack("<IIII", 24, 2, 0x5470000, 0x10000) + text("/usr/lib/libSystem.B.dylib", 27)),
    ]
    head = struct.pack("<IiiIIIII", 0xFEEDFACF, 0x0100000C, 0, 6, len(commands), sum(map(len, commands)), 0x00100085, 0) + b"".join(commands)
    return head.ljust(PAGE, b"\0"), link


def mark(raw):
    """What the kernel recognises an unpacked library by: a sum over its first 16 KB and its last 4."""
    h = 0xCBF29CE484222325
    for part in (raw[:16384], raw[-4096:]):
        for i in range(0, len(part) - 7, 8):
            h = ((h ^ int.from_bytes(part[i:i + 8], "little")) * 0x100000001B3) & (1 << 64) - 1
    return h


def inside(path, name, tmp):
    """The libraries in an app package: name, copy of it, its index line."""
    with zipfile.ZipFile(path) as z, open(path, "rb") as f:
        for i in z.infolist():
            raw = z.read(i) if i.filename.endswith(".so") else b""
            if not image.is_program(raw[:20]):
                continue
            f.seek(i.header_offset + 26)
            n, extra = struct.unpack("<HH", f.read(4))
            at = 0 if i.compress_type else i.header_offset + 30 + n + extra
            copy = tempfile.NamedTemporaryFile(dir=tmp, delete=False)
            copy.write(raw)
            copy.close()
            yield f"{name}!/{i.filename}", copy.name, f"I {name} {at} {len(raw)} {mark(raw):x} {name}!/{i.filename}"


# Whenever a main thread is slow for a moment, the watchdog in every app loads this to sample what the thread does, only for a log. It reads the
# script engine's state from outside, and on the iPhone OpenHarmony's home screen crashed in it. Without it the watchdog does the rest of its work.
LEFT_OUT = {"libthread_sampler.z.so"}


def main():
    args = [a for a in sys.argv[1:] if a != "--linux"]
    linux = "--linux" in sys.argv
    if len(args) != 2:
        raise SystemExit(__doc__)
    source, out = args
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(f"{out}/files")
    programs, index, others, seen, packed = [], [], 0, {}, []
    tmp = tempfile.TemporaryDirectory()
    here = os.path.dirname(os.path.abspath(__file__))
    changed = {}                        # the app packages that Harbor changes, signed again
    for app, by in (("system/app/com.ohos.floatingnavigation/Floatingnavigation.hap", "buttons.py"), ("system/app/SceneBoard/SceneBoard.hap", "gestures.py"),
                    ("system/app/dev.patrickgold.florisboard/FlorisBoard.hap", "keyboard.py")):
        changed[app] = os.path.join(tmp.name, os.path.basename(app))
        subprocess.run([sys.executable, os.path.join(here, "../system", by), f"{source}/{app}", changed[app]], check=True)
    subprocess.run([sys.executable, os.path.join(here, "../system/sign.py"), *changed.values()], check=True)
    for part in ("system", "vendor"):
        for folder, folders, names in os.walk(f"{source}/{part}"):
            folders.sort()
            rel = os.path.relpath(folder, source)
            os.makedirs(f"{out}/files/{rel}", exist_ok=True)
            index.append(f"D /{rel}")
            for name in sorted(names):
                full = changed.get(f"{rel}/{name}", f"{folder}/{name}")
                if name in LEFT_OUT:
                    continue
                if os.path.islink(full):
                    raise SystemExit(f"{full}: links belong in links.txt")
                if is_elf(full) and (full.endswith(STUBS) or image.is_program(open(full, "rb").read(20))):
                    programs.append((f"/{rel}/{name}", full))
                else:
                    shutil.copyfile(full, f"{out}/files/{rel}/{name}")
                    info = os.stat(full)
                    index.append(f"F /{rel}/{name} {info.st_size} {info.st_mode & 0o777:o}")
                    others += 1
                    if name.endswith((".hap", ".hsp")):
                        for program, copy, line in inside(full, f"/{rel}/{name}", tmp.name):
                            programs.append((program, copy))
                            packed.append(line)
    signers = os.path.join(tmp.name, "signers")
    subprocess.run([sys.executable, os.path.join(here, "../system/signers.py"), source, signers], check=True)
    # OpenHarmony looks for changed, new and dropped system apps only when what the build calls itself has changed: so this tells the apps' state.
    apps = hashlib.sha256(open(signers, "rb").read())
    for full in sorted(glob.glob(f"{source}/system/app/*/*.h[as]p")):
        rel = os.path.relpath(full, source)
        with zipfile.ZipFile(changed.get(rel, full)) as z:  # not the file itself: a signature is another one each time
            apps.update(" ".join([rel, *sorted(f"{i.filename} {i.CRC}" for i in z.infolist())]).encode())
    settings = os.path.join(tmp.name, "harbor.para")
    with open(os.path.join(here, "../system/harbor.para")) as f, open(settings, "w") as to:
        to.write(f.read() + f"\n# made by convert/pack.py from the system apps\nconst.product.incremental.version = {apps.hexdigest()[:16]}\n")
    # All sound starts at OpenHarmony's full volume, so that the iPhone's own buttons decide how loud it is.
    volumes, volume = "system/etc/audio/audio_volume_config.xml", os.path.join(tmp.name, "volume.xml")
    with open(f"{source}/{volumes}") as f, open(volume, "w") as to:
        text, times = re.subn(r'(maxidx="(\d+)" defaultidx=)"\d+"', r'\1"\2"', f.read())
        to.write(text)
    if not times:
        raise SystemExit(f"{volumes} is not as expected")
    # iOS lets no app make programs while it runs, so the web engine must read scripts without that. It takes such a switch from one file only.
    sandbox, sandboxed = "system/etc/sandbox/appdata-sandbox.json", os.path.join(tmp.name, "sandbox.json")
    with open(f"{source}/{sandbox}") as f, open(sandboxed, "w") as to:
        rules = json.load(f)
        rules["common"][0]["app-resources"][0]["symbol-links"].append({"target-name": "/system/etc/harbor/web-engine", "check-action-status": "false",
            "link-name": "/data/storage/el1/bundle/arkwebcore/libs/ohos-command-line"})
        json.dump(rules, to, indent=2)
    ours = [("system/etc/app/install_list_capability.json", signers, "644"),
            (volumes, volume, "644"),
            (sandbox, sandboxed, "644"),
            ("system/etc/param/ohos_const/harbor.para", settings, "500"),                        # Harbor's own settings of the stock system
            *((f, f"../system/files/{f}", "644") for f in ("system/etc/harbor/web-engine", "system/etc/communication/netmanager_ext/ethernet_interfaces.json", "system/etc/camera/CameraProfiles.json", "vendor/etc/window/resources/display_manager_config.xml"))]
    for name, mine, mode in ours:
        if not os.path.isdir(os.path.dirname(f"{out}/files/{name}")):
            os.makedirs(os.path.dirname(f"{out}/files/{name}"))
            index.append(f"D /{os.path.dirname(name)}")
        if os.path.lexists(f"{out}/files/{name}"):
            os.remove(f"{out}/files/{name}")
        shutil.copyfile(os.path.join(here, mine), f"{out}/files/{name}")
        index[:] = [line for line in index if not line.startswith(f"F /{name} ")]
        index.append(f"F /{name} {os.path.getsize(f'{out}/files/{name}')} {mode}")
    for library in ("/vendor/lib64/libusb_camera_device_manager.z.so", "/vendor/lib64/libusb_camera_pipeline_core.z.so", "/system/lib64/platformsdk/libark_jsruntime.so", "/system/lib64/libfms.z.so", "/system/lib64/libbms.z.so"):
        if any(name == library for name, _ in programs):
            fixed = os.path.join(tmp.name, os.path.basename(library))
            subprocess.run([sys.executable, os.path.join(here, "../system/libraries.py"), source + library, fixed], check=True)
            programs[:] = [(name, fixed if name == library else full) for name, full in programs]
    pack, at, n, data_at = None, 0, 0, 0

    def finish():
        if pack and not linux:
            head, link = dylib(f"pack{n}.dylib", at)
            pack.write(link)
            pack.seek(0)
            pack.write(head)
        if pack:
            pack.close()

    target = image.LINUX if linux else image.APPLE
    with ProcessPoolExecutor() as pool, open(f"{out}/data.bin", "wb") as data:
        for (name, _), made in zip(programs, pool.map(convert, [(f, target) for _, f in programs], chunksize=8)):
            if isinstance(made, str):                       # a library of an app may be missing: only that app will fail
                if "!/" not in name:
                    raise SystemExit(f"{name}: {made}")
                print(f"left out: {name}: {made}")
                packed = [line for line in packed if not line.endswith(" " + name)]
                continue
            code, start, span, entry = made
            key = hashlib.sha256(code + start).digest()
            if key in seen:                                 # the same library under two names
                index.append(f"P {name} {seen[key]}")
                continue
            if pack is None or at + len(code) > MOST:
                finish()
                n, at = n + (pack is not None), 0
                pack = open(f"{out}/pack{n}.{'bin' if linux else 'dylib'}", "wb")
                if not linux:
                    pack.write(bytes(PAGE))
            pack.write(code)
            data.write(start + bytes(-len(start) % PAGE))
            seen[key] = f"{n} {at} {len(code)} {data_at} {len(start)} {span} {entry}"
            index.append(f"P {name} {seen[key]}")
            at += len(code)
            data_at += image.up(len(start))
        finish()
    with open(f"{source}/links.txt") as f:
        links = ["L " + line.strip() for line in f if line.strip()]
    with open(f"{out}/index", "w") as f:
        f.write("\n".join(index + packed + links) + "\n")
    print(f"{len(programs)} programs in {n + 1} packs, {others} other files, {len(links)} links")


if __name__ == "__main__":
    main()
