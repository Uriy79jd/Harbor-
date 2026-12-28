#!/usr/bin/env python3
"""Convert programs and system files, and lay out what the app needs to run them.

usage: package_system.py <system files> <own programs> <out> <platform> [--app Harbor.app]

Without --app: <out>/<name>.dylib, <out>/list.txt, for tests. With it: a framework each inside the app, and list.txt and the files
that are not programs (settings and the like) in Harbor.app/hos.
"""
import argparse, os, plistlib, re, shutil, sys
from concurrent.futures import ProcessPoolExecutor
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import elf2dylib


def convert(job):
    src, dst, name, platform = job
    try:
        img = elf2dylib.Image(open(src, "rb").read())
        out = elf2dylib.macho(img, name, platform)
    except elf2dylib.Unsupported as e:
        return f"{src}: {e}"
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    with open(dst, "wb") as f:
        f.write(out)
    return None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("system"), ap.add_argument("own"), ap.add_argument("out"), ap.add_argument("platform"), ap.add_argument("--app")
    a = ap.parse_args()
    jobs, lines, plain, names = [], [], [], set()
    # Settings of our own go beside the image's files.
    shutil.copytree(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "overlay"), a.system, dirs_exist_ok=True)

    def add(src, guest):
        name = "H_" + re.sub(r"[^A-Za-z0-9]", "_", os.path.basename(guest))
        while name.lower() in names:
            name += "x"
        names.add(name.lower())
        if a.app:
            fw = os.path.join(a.app, "Frameworks", name + ".framework")
            jobs.append((src, os.path.join(fw, name), name, a.platform))
        else:
            jobs.append((src, os.path.join(a.out, name + ".dylib"), name, a.platform))
        lines.append(f"P {guest} {name}")

    for f in sorted(os.listdir(a.own)):
        if f.endswith(".elf"):
            add(os.path.join(a.own, f), "/system/bin/harbor_home" if f == "home.elf" else "/harbor/" + f[:-4])
        elif f.endswith(".so"):                         # the graphics driver, where OpenHarmony keeps a phone maker's
            add(os.path.join(a.own, f), "/vendor/lib64/chipsetsdk/" + f)
    have = set()
    for d, _, files in (x for top in ("system", "vendor") for x in os.walk(os.path.join(a.system, top))):
        for f in sorted(files):
            p = os.path.join(d, f)
            guest = "/" + os.path.relpath(p, a.system)
            if os.path.islink(p):
                continue
            have.add(guest)
            with open(p, "rb") as h:
                head = h.read(20)
            elf = head[:4] == b"\x7fELF" and head[16:20] == b"\3\0\xb7\0" and not f.endswith(".an")    # .an: ArkCompiler's own format
            add(p, guest) if elf else plain.append((p, guest))
    # The image's own links, as far as what they lead to is here.
    links = dict(l.split() for l in open(os.path.join(a.system, "links.txt")) if len(l.split()) == 2)
    links.update({"/bin": "/system/bin", "/lib": "/system/lib", "/lib64": "/system/lib64", "/etc": "/system/etc"})
    for path, target in sorted(links.items()):
        full = os.path.normpath(os.path.join(os.path.dirname(path), target))
        for _ in range(8):
            if full in links:
                full = os.path.normpath(os.path.join(os.path.dirname(full), links[full]))
        if full in have or any(h.startswith(full + "/") for h in have):
            if path not in have:
                lines.append(f"L {path} {target}")

    with ProcessPoolExecutor() as pool:
        problems = [p for p in pool.map(convert, jobs, chunksize=4) if p]
    if problems:
        sys.exit("\n".join(problems))
    base = os.path.join(a.app, "hos") if a.app else a.out
    os.makedirs(base, exist_ok=True)
    with open(os.path.join(base, "list.txt"), "w") as f:
        f.write("\n".join(lines) + "\n")
    if a.app:
        for p, guest in plain:
            os.makedirs(os.path.dirname(base + guest), exist_ok=True)
            shutil.copyfile(p, base + guest)
        for n in ("LICENSE", "NOTICE.txt"):
            shutil.copyfile(os.path.join(a.system, n), os.path.join(base, n))
        for _, dst, name, _ in jobs:
            with open(os.path.join(os.path.dirname(dst), "Info.plist"), "wb") as f:
                plistlib.dump({"CFBundleExecutable": name, "CFBundleIdentifier": "com.uriy79jd.harbor." + name.replace("_", "-"),
                               "CFBundleInfoDictionaryVersion": "6.0", "CFBundleName": name, "CFBundlePackageType": "FMWK",
                               "CFBundleShortVersionString": "1.0", "CFBundleVersion": "1", "MinimumOSVersion": "17.0"}, f)
    print(f"{len(jobs)} programs and libraries, {sum(l[0] == 'L' for l in lines)} links, {len(plain)} other files")


if __name__ == "__main__":
    main()
