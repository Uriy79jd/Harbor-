#!/usr/bin/env python3
"""Turn a HarmonyOS program (arm64 ELF, static-PIE) into a Mach-O dylib that iOS will load.

The program's own machine code is kept. iOS only runs code that is signed and in place, so this
happens ahead of time: segments keep their distances from each other, and only the few instructions that
talk to the kernel are replaced with branches to small stubs:

  svc #0                -> Harbor's stand-in kernel (runtime/harbor_syscall.c)
  mrs/msr tpidr_el0     -> a per-thread slot Harbor owns (iOS overwrites the real register)
  blr xN / br xN        -> the same jump, after reading a word at its target. An iPhone kills the whole app for running
                           code at an address that has none; a failed read is an ordinary crash, which Harbor can contain

Layout:  __TEXT (header + stubs) | the program's segments | __HSLOTS (manifest) | __LINKEDIT
"""
import argparse, hashlib, struct, sys

PAGE = 0x4000
PLATFORMS = {"macos": (1, "13.0"), "ios": (2, "17.0"), "ios-simulator": (7, "17.0")}
MAGIC = 0x3130524F42524148  # "HARBOR01"
SLOT_SYSCALL, SLOT_TPOFF = 8, 16

# tools/trampoline.S, assembled. The `nop` becomes an adrp to the slots page.
TRAMPOLINE = [
0xd10c43ff,0xa90007e0,0xa9010fe2,0xa90217e4,0xa9031fe6,0xa90427e8,0xa9052fea,0xa90637ec,0xa9073fee,0xa90847f0,
0xf9004ff3,0xa90a57f4,0xa90b5ff6,0xa90c67f8,0xa90d6ffa,0xa90e77fc,0xf9007bfe,0xd53b4209,0xd53b440a,0xd53b442b,
0xf9007fe9,0xa9102fea,0xad0887e0,0xad098fe2,0xad0a97e4,0xad0b9fe6,0xad0ca7e8,0xad0dafea,0xad0eb7ec,0xad0fbfee,
0xad10c7f0,0xad11cff2,0xad12d7f4,0xad13dff6,0xad14e7f8,0xad15effa,0xad16f7fc,0xad17fffe,0x910003e0,0xd503201f,
0xf9400529,0xd63f0120,0xad4887e0,0xad498fe2,0xad4a97e4,0xad4b9fe6,0xad4ca7e8,0xad4dafea,0xad4eb7ec,0xad4fbfee,
0xad50c7f0,0xad51cff2,0xad52d7f4,0xad53dff6,0xad54e7f8,0xad55effa,0xad56f7fc,0xad57fffe,0xf9407fe9,0xa9502fea,
0xd51b4209,0xd51b440a,0xd51b442b,0xa94007e0,0xa9410fe2,0xa94217e4,0xa9431fe6,0xa94427e8,0xa9452fea,0xa94637ec,
0xa9473fee,0xa94847f0,0xf9407bfe,0x910c43ff,0xd65f03c0]
NOP = 0xd503201f


def die(msg):
    sys.exit("elf2dylib: " + msg)


def up(x, a=PAGE):
    return (x + a - 1) & ~(a - 1)


def branch(src, dst, link=False):
    d = dst - src
    if d & 3 or not -(1 << 27) <= d < (1 << 27):
        die(f"branch out of range: {src:#x} -> {dst:#x}")
    return (0x94000000 if link else 0x14000000) | ((d >> 2) & 0x3FFFFFF)


def adrp(reg, src, dst):
    d = (dst >> 12) - (src >> 12)
    if not -(1 << 20) <= d < (1 << 20):
        die("adrp out of range")
    return 0x90000000 | ((d & 3) << 29) | (((d >> 2) & 0x7FFFF) << 5) | reg


class Elf:
    def __init__(self, data):
        self.data = data
        if len(data) < 64 or data[:4] != b"\x7fELF" or data[4] != 2 or data[5] != 1:
            die("not a 64-bit little-endian ELF file")
        (self.type, machine, _, self.entry, phoff, shoff, _, _, phentsize, self.phnum, shentsize, shnum, _) = \
            struct.unpack_from("<HHIQQQIHHHHHH", data, 16)
        if machine != 183:
            die("not an arm64 program")
        if self.type != 3:
            die("program has a fixed address; build it with -static-pie")
        self.loads, self.phdr_vaddr = [], None
        for i in range(self.phnum):
            t, flags, off, vaddr, _, filesz, memsz, _ = struct.unpack_from("<IIQQQQQQ", data, phoff + i * phentsize)
            if t == 3:
                die("dynamically linked programs are not supported yet; build it with -static-pie")
            if t == 1 and memsz:
                if off + filesz > len(data):
                    die("truncated file")
                self.loads.append((vaddr, memsz, off, filesz, flags))
                if off <= phoff < off + filesz:
                    self.phdr_vaddr = vaddr + phoff - off
        if not self.loads or self.phdr_vaddr is None:
            die("no loadable program headers")
        self.exec_ranges = []
        for i in range(shnum):
            _, stype, sflags, addr, _, size = struct.unpack_from("<IIQQQQ", data, shoff + i * shentsize)
            if stype == 1 and sflags & 4:
                self.exec_ranges.append((addr, addr + size))
        if not self.exec_ranges:
            self.exec_ranges = [(v, v + fs) for v, _, _, fs, fl in self.loads if fl & 1]


def convert(elf, name, platform):
    # The program's segments, on 16 KiB pages.
    segs, last = [], 0
    for vaddr, memsz, off, filesz, flags in sorted(elf.loads):
        lo, hi = vaddr & ~(PAGE - 1), up(vaddr + memsz)
        if lo < last:
            die("two segments share a 16 KiB page; link with -Wl,-z,max-page-size=16384,-z,separate-loadable-segments")
        if flags & 1 and flags & 2:
            die("a segment is both writable and executable")
        blob = bytes(vaddr - lo) + elf.data[off:off + filesz]
        segs.append([lo, hi, bytearray(blob), flags])
        last = hi

    sites, jumps = [], []
    for lo, hi, blob, flags in segs:
        if not flags & 1:
            continue
        for a, b in elf.exec_ranges:
            for va in range(max(a, lo), min(b, lo + len(blob)) - 3, 4):
                w = struct.unpack_from("<I", blob, va - lo)[0]
                if w == 0xD4000001:
                    sites.append((va, "svc", 0))
                elif w & ~31 == 0xD53BD040:
                    sites.append((va, "get", w & 31))
                elif w & ~31 == 0xD51BD040:
                    sites.append((va, "set", w & 31))
                elif w & 0xFFFFFC1F == 0xD63F0000 and w >> 5 & 31 != 30:
                    jumps.append((va, "blr", w >> 5 & 31))
                elif w & 0xFFFFFC1F == 0xD61F0000:
                    # A switch computes its target with an add just before; those are always good, and often hot.
                    prev = struct.unpack_from("<I", blob, va - lo - 4)[0] if va - 4 >= lo else 0
                    if not (prev & 0x7F000000 in (0x0B000000, 0x11000000) and prev & 31 == w >> 5 & 31):
                        jumps.append((va, "br", w >> 5 & 31))
                elif w & 0xFFFF0000 == 0xD5380000:
                    die(f"reads a protected system register at {va:#x} ({w:#010x})")
                elif w & ~31 == 0xD53B0020:
                    die(f"reads ctr_el0 at {va:#x}, which iOS does not allow")

    # __TEXT: Mach-O header, then trampoline, then one stub per site.
    stubs_at = 0x1000
    text_size = up(stubs_at + 4 * len(TRAMPOLINE) + sum(16 if k == "svc" else 32 for _, k, _ in sites) + 8 * 31)
    base = text_size                    # where the program's address 0 lands
    slots = base + last
    linkedit = slots + PAGE

    code, pc = [], stubs_at
    def emit(*words):
        nonlocal pc
        code.extend(words)
        pc += 4 * len(words)
    emit(*[adrp(9, stubs_at + 4 * i, slots) if w == NOP else w for i, w in enumerate(TRAMPOLINE)])
    counts = {"svc": 0, "get": 0, "set": 0}
    for va, kind, reg in sites:
        site, stub = base + va, pc
        for lo, hi, blob, _ in segs:
            if lo <= va < hi:
                struct.pack_into("<I", blob, va - lo, branch(site, stub))
        counts[kind] += 1
        if kind == "svc":
            emit(0xA9BF7BFD, branch(pc + 4, stubs_at, link=True), 0xA8C17BFD, branch(pc + 12, site + 4))
        else:
            a, b = [r for r in (16, 17, 15) if r != reg][:2]
            emit(0xA9BF03E0 | b << 10 | a)                       # stp xA, xB, [sp, #-16]!
            emit(adrp(a, pc, slots))
            emit(0xF9400000 | (SLOT_TPOFF // 8) << 10 | a << 5 | a)  # ldr xA, [xA, #SLOT_TPOFF]
            emit(0xD53BD060 | b)                                 # mrs xB, tpidrro_el0
            emit(0x927DF000 | b << 5 | b)                        # and xB, xB, #~7
            emit((0xF8606800 if kind == "get" else 0xF8206800) | a << 16 | b << 5 | reg)
            emit(0xA8C103E0 | b << 10 | a)                       # ldp xA, xB, [sp], #16
            emit(branch(pc, site + 4))
    checked = {}                        # one check-and-jump per register: ldr wzr, [xN]; br xN
    for va, kind, reg in jumps:
        if reg not in checked:
            checked[reg] = pc
            emit(0xB940001F | reg << 5, 0xD61F0000 | reg << 5)
        for lo, hi, blob, _ in segs:
            if lo <= va < hi:           # bl leaves the same return address behind as blr did
                struct.pack_into("<I", blob, va - lo, branch(base + va, checked[reg], link=kind == "blr"))
    counts["jump"] = len(jumps)
    text = bytearray(text_size)
    struct.pack_into(f"<{len(code)}I", text, stubs_at, *code)

    manifest = bytearray(PAGE)
    struct.pack_into("<QQQqQQQQQQ", manifest, 0, MAGIC, 0, 0, base - slots, elf.entry, elf.phdr_vaddr, elf.phnum, last,
                     counts["svc"], counts["get"] + counts["set"])

    # __LINKEDIT: empty fixups, an export trie with one name, a one-entry symbol table.
    out_segs = [("__TEXT", 0, text_size, text, 5)]
    letters = {4: "R", 5: "X", 6: "W"}
    for i, (lo, hi, blob, flags) in enumerate(segs):
        prot = 5 if flags & 1 else 6 if flags & 2 else 4
        prot = {4: 1, 5: 5, 6: 3}[prot]
        out_segs.append((f"__HOS_{'RWX'[{1: 0, 3: 1, 5: 2}[prot]]}{i}", base + lo, hi - lo, blob, prot))
    out_segs.append(("__HSLOTS", slots, PAGE, manifest, 3))
    nseg = len(out_segs) + 1

    symbol = b"_harbor_manifest"
    starts = struct.pack("<I", nseg) + bytes(4 * nseg)
    fixups = struct.pack("<7I", 0, 32, 32 + len(starts), 32 + len(starts), 0, 1, 0) + bytes(4) + starts
    fixups += bytes(-len(fixups) % 8)
    def uleb(v):
        o = b""
        while True:
            o += bytes([v & 127 | (128 if v > 127 else 0)])
            v >>= 7
            if not v:
                return o
    term = b"\0" + uleb(slots)
    child = bytes([len(term)]) + term + b"\0"
    root = b"\0\x01" + symbol + b"\0"
    trie = root + bytes([len(root) + 1]) + child
    trie += bytes(-len(trie) % 8)
    strtab = b" \0" + symbol + b"\0"
    strtab += bytes(-len(strtab) % 8)

    file_segs, off = [], 0
    for sname, va, vsize, blob, prot in out_segs:
        fsize = up(len(blob))
        file_segs.append((sname, va, vsize, off, fsize, prot))
        off += fsize
    le_off = off
    nlist = struct.pack("<IBBHQ", 2, 0x0F, 2, 0, slots)     # external, defined in section 2
    le = fixups + trie + nlist + strtab
    o_fix, o_trie = le_off, le_off + len(fixups)
    o_sym, o_str = o_trie + len(trie), o_trie + len(trie) + len(nlist)

    cmds = []
    for sname, va, vsize, foff, fsize, prot in file_segs + [("__LINKEDIT", linkedit, up(len(le)), le_off, len(le), 1)]:
        # Signing tools find the room left after the load commands by looking for the first section, so __TEXT needs one.
        sect = b""
        if sname == "__TEXT":
            sect = struct.pack("<16s16sQQ8I", b"__stubs_harbor", b"__TEXT", stubs_at, 4 * len(code), stubs_at, 2, 0, 0, 0x80000400, 0, 0, 0)
        elif sname == "__HSLOTS":
            sect = struct.pack("<16s16sQQ8I", b"__manifest", b"__HSLOTS", va, 80, foff, 3, 0, 0, 0, 0, 0, 0)
        cmds.append(struct.pack("<II16sQQQQiiII", 0x19, 72 + len(sect), sname.encode(), va, vsize, foff, fsize, prot, prot,
                                len(sect) // 80, 0) + sect)
    def dylib(cmd, path):
        p = path.encode() + b"\0"
        p += bytes(-(24 + len(p)) % 8)
        return struct.pack("<IIIIII", cmd, 24 + len(p), 24, 2, 0x10000, 0x10000) + p
    cmds.append(dylib(0xD, f"@rpath/{name}.framework/{name}"))
    cmds.append(struct.pack("<IIII", 0x80000034, 16, o_fix, len(fixups)))
    cmds.append(struct.pack("<IIII", 0x80000033, 16, o_trie, len(trie)))
    cmds.append(struct.pack("<IIIIII", 0x2, 24, o_sym, 1, o_str, len(strtab)))
    cmds.append(struct.pack("<20I", 0xB, 80, 0, 0, 0, 1, 1, 0, *([0] * 12)))
    digest = bytearray(hashlib.sha256(elf.data + platform.encode()).digest()[:16])
    digest[6], digest[8] = digest[6] & 15 | 0x50, digest[8] & 63 | 128
    cmds.append(struct.pack("<II", 0x1B, 24) + bytes(digest))
    pid, minos = PLATFORMS[platform]
    major, minor = map(int, minos.split("."))
    cmds.append(struct.pack("<IIIIII", 0x32, 24, pid, major << 16 | minor << 8, major << 16 | minor << 8, 0))
    cmds.append(dylib(0xC, "/usr/lib/libSystem.B.dylib"))
    lc = b"".join(cmds)
    header = struct.pack("<IIIIIIII", 0xFEEDFACF, 0x0100000C, 0, 6, len(cmds), len(lc), 0x00100085, 0)
    if len(header) + len(lc) + 64 > stubs_at:
        die("too many segments")
    text[:len(header) + len(lc)] = header + lc

    out = bytearray()
    for (_, _, _, blob, _), (_, _, _, foff, fsize, _) in zip(out_segs, file_segs):
        out += bytes(blob) + bytes(fsize - len(blob))
    return bytes(out + le), counts


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("elf")
    ap.add_argument("out")
    ap.add_argument("--name", default="HarmonyHello")
    ap.add_argument("--platform", choices=PLATFORMS, default="ios")
    a = ap.parse_args()
    data, counts = convert(Elf(open(a.elf, "rb").read()), a.name, a.platform)
    with open(a.out, "wb") as f:
        f.write(data)
    print(f"{a.out}: {len(data)} bytes, {counts['svc']} system calls and {counts['get'] + counts['set']} thread-register uses redirected, "
          f"{counts['jump']} jumps checked")


if __name__ == "__main__":
    main()
