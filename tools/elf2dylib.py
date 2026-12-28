#!/usr/bin/env python3
"""Turn a HarmonyOS program or shared library (arm64 ELF) into a Mach-O dylib that iOS will load.

The machine code is kept. iOS only runs code that is signed and in place, so everything that has to change is changed here, ahead
of time:

1. Pages. HarmonyOS files are laid out for 4 KiB pages, and most have code and writable data within the same 16 KiB. iOS pages are
   16 KiB and are never both. All writable data therefore moves up by a multiple of 4 KiB, and every reference to it follows: adrp
   and adr instructions, relocations, symbols, the dynamic table, and the exception tables. The code itself does not move.
2. Instructions that talk to the kernel or that iOS does not allow become branches to small stubs behind the code:
     svc #0                -> Harbor's stand-in kernel (runtime/harbor_calls.c)
     mrs/msr tpidr_el0     -> a per-thread slot Harbor owns (iOS overwrites the real register)
     mrs ctr_el0, id regs  -> a fixed answer
     blr xN / br xN        -> the same jump, after reading a word at its target. An iPhone kills the whole app for running code
                              at an address that has none; a failed read is an ordinary crash, which Harbor can contain

The result, seen from its address 0, is again a valid ELF image with two segments, and that is what HarmonyOS's own dynamic linker is
shown. Layout:  __TEXT (Mach-O header) | __HOS_X (ELF headers, constants, code, stubs) | __HOS_W (manifest page, data) | __LINKEDIT
"""
import argparse, hashlib, struct, sys
from array import array

PAGE = 0x4000
PLATFORMS = {"macos": (1, "13.0"), "ios": (2, "17.0"), "ios-simulator": (7, "17.0")}
MAGIC = 0x3230524F42524148  # "HARBOR02"
SLOT_SYSCALL, SLOT_TPOFF = 8, 16
CTR_EL0 = 0x8444C004        # 64-byte lines, what Linux reports on common phones

# tools/trampoline.S, assembled. The `nop` becomes an adrp to the manifest page.
TRAMPOLINE = [
0xd10c43ff,0xa90007e0,0xa9010fe2,0xa90217e4,0xa9031fe6,0xa90427e8,0xa9052fea,0xa90637ec,0xa9073fee,0xa90847f0,
0xf9004ff3,0xa90a57f4,0xa90b5ff6,0xa90c67f8,0xa90d6ffa,0xa90e77fc,0xf9007bfe,0xd53b4209,0xd53b440a,0xd53b442b,
0xf9007fe9,0xa9102fea,0xad0887e0,0xad098fe2,0xad0a97e4,0xad0b9fe6,0xad0ca7e8,0xad0dafea,0xad0eb7ec,0xad0fbfee,
0xad10c7f0,0xad11cff2,0xad12d7f4,0xad13dff6,0xad14e7f8,0xad15effa,0xad16f7fc,0xad17fffe,0x910003e0,0xd503201f,
0xf9400529,0xd63f0120,0xad4887e0,0xad498fe2,0xad4a97e4,0xad4b9fe6,0xad4ca7e8,0xad4dafea,0xad4eb7ec,0xad4fbfee,
0xad50c7f0,0xad51cff2,0xad52d7f4,0xad53dff6,0xad54e7f8,0xad55effa,0xad56f7fc,0xad57fffe,0xf9407fe9,0xa9502fea,
0xd51b4209,0xd51b440a,0xd51b442b,0xa94007e0,0xa9410fe2,0xa94217e4,0xa9431fe6,0xa94427e8,0xa9452fea,0xa94637ec,
0xa9473fee,0xa94847f0,0xf9407bfe,0x910c43ff,0xd65f03c0]
NOP = 0xD503201F
PT_LOAD, PT_DYNAMIC, PT_INTERP, PT_PHDR, PT_TLS, PT_EH_FRAME, PT_STACK = 1, 2, 3, 6, 7, 0x6474E550, 0x6474E551
DT_POINTERS = {3, 4, 5, 6, 7, 12, 13, 17, 23, 25, 26, 32, 36, 0x6FFFFEF5, 0x6FFFFFF0, 0x6FFFFFFC, 0x6FFFFFFE}


class Unsupported(Exception):
    pass


def need(ok, msg):
    if not ok:
        raise Unsupported(msg)


def up(x, a=PAGE):
    return (x + a - 1) & ~(a - 1)


def sext(v, bits):
    return v - (1 << bits) if v >> (bits - 1) & 1 else v


def branch(src, dst, link=False):
    d = dst - src
    need(not d & 3 and -(1 << 27) <= d < (1 << 27), "a branch does not reach")
    return (0x94000000 if link else 0x14000000) | (d >> 2 & 0x3FFFFFF)


def adrp(reg, src, dst):
    d = (dst >> 12) - (src >> 12)
    need(-(1 << 20) <= d < (1 << 20), "adrp does not reach")
    return 0x90000000 | (d & 3) << 29 | (d >> 2 & 0x7FFFF) << 5 | reg


def adr(reg, src, dst):
    d = dst - src
    if not -(1 << 20) <= d < (1 << 20):
        return None
    return 0x10000000 | (d & 3) << 29 | (d >> 2 & 0x7FFFF) << 5 | reg


class Reader:
    """Walks the variable-length numbers of the exception tables."""
    def __init__(self, mem, at):
        self.m, self.at = mem, at

    def u8(self):
        self.at += 1
        return self.m[self.at - 1]

    def uleb(self):
        v = s = 0
        while True:
            b = self.u8()
            v |= (b & 127) << s
            s += 7
            if b < 128:
                return v

    def sleb(self):
        v = s = 0
        while True:
            b = self.u8()
            v |= (b & 127) << s
            s += 7
            if b < 128:
                return v - (1 << s) if b & 64 else v

    SIZES = {0: 8, 2: 2, 3: 4, 4: 8, 10: 2, 11: 4, 12: 8}

    def encoded(self, enc):
        """Returns (where it is, its size, the address it names); address 0 is none."""
        at, fmt = self.at, enc & 15
        if enc == 0xFF:
            return at, 0, 0
        if fmt in (1, 9):
            v = self.uleb() if fmt == 1 else self.sleb()
            return at, 0, v
        n = self.SIZES[fmt]
        v = int.from_bytes(self.m[at:at + n], "little", signed=fmt >= 8)
        self.at += n
        return at, n, (v + (at if enc & 0x70 == 0x10 else 0)) if v else 0


class Image:
    """An ELF file as it is in memory, with its data moved away from its code."""

    def __init__(self, raw):
        need(len(raw) > 64 and raw[:4] == b"\x7fELF" and raw[4] == 2 and raw[5] == 1, "not a 64-bit little-endian ELF file")
        etype, machine, _, self.entry, phoff, shoff, _, _, phsize, phnum, shsize, shnum, _ = struct.unpack_from("<HHIQQQIHHHHHH", raw, 16)
        need(machine == 183, "not an arm64 file")
        need(etype == 3, "it has a fixed address")
        self.ph = [list(struct.unpack_from("<IIQQQQQQ", raw, phoff + i * phsize)) for i in range(phnum)]
        loads = sorted((p for p in self.ph if p[0] == PT_LOAD and p[6]), key=lambda p: p[3])
        need(loads and loads[0][3] == 0 and loads[0][2] == 0 and phoff == 64, "an unusual layout")
        still, moving = [p for p in loads if not p[1] & 2], [p for p in loads if p[1] & 2]
        need(not any(p[1] & 1 for p in moving), "a segment is both writable and executable")
        self.code_end = max(p[3] + p[6] for p in still)
        need(all(p[5] == p[6] for p in still), "a constant segment with unfilled space")
        self.data_lo = min((p[3] for p in moving), default=up(self.code_end, 4096))
        self.data_hi = max((p[3] + p[6] for p in moving), default=self.data_lo)
        need(self.data_lo & ~4095 >= self.code_end - 1 & ~4095 and (not moving or self.data_lo >> 12 > self.code_end - 1 >> 12),
             "code and data share a 4 KiB page")
        self.has_interp = any(p[0] == PT_INTERP for p in self.ph)
        self.raw, self.moving = raw, moving

        self.mem = bytearray(self.code_end)
        for p in still:
            self.mem[p[3]:p[3] + p[5]] = raw[p[2]:p[2] + p[5]]
        self.data = bytearray(max((p[3] + p[5] for p in moving), default=self.data_lo) - (self.data_lo & ~4095))
        for p in moving:
            o = p[3] - (self.data_lo & ~4095)
            self.data[o:o + p[5]] = raw[p[2]:p[2] + p[5]]

        self.code = []
        for i in range(shnum):
            _, stype, sflags, addr, _, size = struct.unpack_from("<IIQQQQ", raw, shoff + i * shsize)
            if stype == 1 and sflags & 4 and size:
                self.code.append((addr, addr + size))
        if not self.code:
            self.code = [(p[3], p[3] + p[5]) for p in still if p[1] & 1]
        self.counts = {"svc": 0, "tls": 0, "jump": 0, "data": 0}
        self._unpack()
        self._scan()
        self._place()
        self._move()
        self._stubs()

    def in_data(self, a):
        return self.data_lo <= a <= self.data_hi and self.moving

    # ---- packed relocations

    def _unpack(self):
        """HarmonyOS packs its relocations (Android's APS2). Their values depend on addresses, so they are written out again: plain
        ones, and the many that only add the load address as a RELR bitmap, which its linker also reads."""
        self.dynamic, self.extra, self.relr = [], [], []
        for p in self.ph:
            if p[0] == PT_DYNAMIC:
                need(self.in_data(p[3]), "a constant dynamic table")
                for o in range(self._dat(p[3]), self._dat(p[3]) + p[5], 16):
                    e = struct.unpack_from("<QQ", self.data, o)
                    if not e[0]:
                        break
                    self.dynamic.append(e)
        dyn = dict(self.dynamic)
        need(not {17, 22, 0x6000000F, 0x6FFFE000} & set(dyn), "relocations of an unknown kind")
        at = dyn.get(0x60000011)
        if at is None:
            self.packed = False
            return
        need(7 not in dyn, "packed and plain relocations together")
        self.packed = True
        self.relr = self._relr_places(dyn)[0]
        need(self.mem[at:at + 4] == b"APS2", "packed relocations of an unknown kind")
        r = Reader(self.mem, at + 4)
        left, off, add = r.sleb(), r.sleb(), 0
        while left > 0:
            n, flags = r.sleb(), r.sleb()
            step = r.sleb() if flags & 2 else 0
            info = r.sleb() if flags & 1 else 0
            if flags & 8 and flags & 4:
                add += r.sleb()
            for _ in range(n):
                off += step if flags & 2 else r.sleb()
                if not flags & 1:
                    info = r.sleb()
                if flags & 8 and not flags & 4:
                    add += r.sleb()
                if not flags & 8:
                    add = 0
                need(self.in_data(off), "a relocation in the code")
                if info == 1027 and not off & 7 and off + 8 <= (self.data_lo & ~4095) + len(self.data):
                    struct.pack_into("<q", self.data, self._dat(off), add)
                    self.relr.append(off)
                else:
                    self.extra.append((off, info & 0xFFFFFFFFFFFFFFFF, add))
            left -= n
        self.relr.sort()
        words, i = [], 0
        while i < len(self.relr):
            base = self.relr[i]
            words.append(base)
            i += 1
            base += 8
            while True:
                bits = 0
                while i < len(self.relr) and self.relr[i] - base < 63 * 8:
                    bits |= 1 << ((self.relr[i] - base) // 8)
                    i += 1
                if not bits:
                    break
                words.append(bits << 1 | 1)
                base += 63 * 8
        self.relr_words = words

    def _relr_places(self, dyn):
        """The addresses a RELR table names, and where in the table whole addresses stand."""
        where, places, starts = 0, [], []
        if 36 in dyn:
            for at in range(dyn[36], dyn[36] + dyn.get(35, 0), 8):
                e, = struct.unpack_from("<Q", self.mem, at)
                if not e & 1:
                    places.append(e)
                    starts.append(at)
                    where = e + 8
                else:
                    places += [where + 8 * i for i in range(63) if e >> (i + 1) & 1]
                    where += 63 * 8
        return places, starts

    # ---- instructions

    def _scan(self):
        """Find every instruction that has to change."""
        self.sites, self.jumps, self.refs = [], [], []
        page_lo, page_hi = self.data_lo & ~4095, self.data_hi & ~4095
        for a, b in self.code:
            words = array("I", bytes(self.mem[a:a + ((b - a) & ~3)]))
            if sys.byteorder == "big":
                words.byteswap()
            for i, w in enumerate(words):
                top = w >> 24
                if top & 0x9F == 0x90:                                  # adrp
                    pc = a + 4 * i
                    t = (pc & ~4095) + (sext((w >> 5 & 0x7FFFF) << 2 | w >> 29 & 3, 21) << 12)
                    if page_lo <= t <= page_hi:
                        self.refs.append((pc, "adrp", w, t))
                elif top & 0x9F == 0x10:                                # adr; the linker leaves a nop where the pair began
                    pc = a + 4 * i
                    t = pc + sext((w >> 5 & 0x7FFFF) << 2 | w >> 29 & 3, 21)
                    if self.in_data(t) and i and words[i - 1] == NOP:
                        self.refs.append((pc, "adr", w, t))
                elif top == 0xD6 and w & 0xFFDFFC1F == 0xD61F0000:      # br, blr
                    reg, link = w >> 5 & 31, w >> 21 & 1
                    if link:
                        if reg != 30:
                            self.jumps.append((a + 4 * i, True, reg))
                    else:
                        # A switch computes its target with an add just before; those are always good, and often hot.
                        prev = words[i - 1] if i else 0
                        if not (prev & 0x7F000000 in (0x0B000000, 0x11000000) and prev & 31 == reg):
                            self.jumps.append((a + 4 * i, False, reg))
                elif top == 0xD4:
                    if w & 0xFFE0001F == 0xD4000001:
                        self.sites.append((a + 4 * i, "svc", 0))
                elif top == 0xD5:
                    if w & ~31 == 0xD53BD040:
                        self.sites.append((a + 4 * i, "get", w & 31))
                    elif w & ~31 == 0xD51BD040:
                        self.sites.append((a + 4 * i, "set", w & 31))
                    elif w & ~31 == 0xD53B0020:
                        self.sites.append((a + 4 * i, "ctr", w & 31))
                    elif w & 0xFFFF0000 == 0xD5380000:                  # what kind of processor is this: nothing special
                        struct.pack_into("<I", self.mem, a + 4 * i, 0xD2800000 | w & 31)

    def _place(self):
        self.stubs = up(self.code_end, 16)
        size = 4 * len(TRAMPOLINE) + sum(16 if k == "svc" else 32 for _, k, _ in self.sites) + 8 * 31
        self.tables = up(self.stubs + size, 16)
        if self.packed:
            size = self.tables - self.stubs + 24 * len(self.extra) + 8 * len(self.relr_words)
        self.manifest = up(self.stubs + size)
        self.delta = self.manifest + PAGE - (self.data_lo & ~4095) if self.moving else 0
        self.data_at = (self.data_lo & ~4095) + self.delta if self.moving else self.manifest + PAGE
        self.span = up(self.data_hi + self.delta) if self.moving else self.manifest + PAGE

    # ---- references to the data

    def _fix32(self, at, size):
        """A self-relative number in the constants that names something in the data."""
        if at in self._fixed:
            return
        self._fixed.add(at)
        v = int.from_bytes(self.mem[at:at + size], "little", signed=True) + self.delta
        self.mem[at:at + size] = v.to_bytes(size, "little", signed=True)

    def _dat(self, va):
        return va - (self.data_lo & ~4095)

    def _move(self):
        d = self.delta
        if not d:
            return
        for pc, kind, w, t in self.refs:
            if kind == "adrp":
                new = adrp(w & 31, pc, t + d)
            else:
                new = adr(w & 31, pc, t + d)
                if new is None:             # out of reach: put the pair back that the linker had shortened
                    struct.pack_into("<I", self.mem, pc - 4, adrp(w & 31, pc - 4, t + d))
                    new = 0x91000000 | (t + d & 4095) << 10 | (w & 31) << 5 | w & 31
            struct.pack_into("<I", self.mem, pc, new)
        self.counts["data"] = len(self.refs)

        dyn = dict(self.dynamic)
        for p in self.ph:
            if p[0] == PT_DYNAMIC:
                for i, (tag, val) in enumerate(self.dynamic):
                    if tag in DT_POINTERS and self.in_data(val):
                        val += d
                    self.dynamic[i] = (tag, val)
                    struct.pack_into("<Q", self.data, self._dat(p[3]) + 16 * i + 8, val)
        if self.packed:
            for va in self.relr:
                v, = struct.unpack_from("<Q", self.data, self._dat(va))
                if self.in_data(v):
                    struct.pack_into("<Q", self.data, self._dat(va), v + d)
            self.relr_words = [w if w & 1 else w + d for w in self.relr_words]
            self.extra = [(o + d, i, a + d if i & 0xFFFFFFFF in (1027, 1032) and self.in_data(a) else a) for o, i, a in self.extra]
        for table, size in ((dyn.get(7), dyn.get(8, 0)), (dyn.get(23), dyn.get(2, 0))):
            if not table:
                continue
            for at in range(table, table + size, 24):
                off, info, add = struct.unpack_from("<QQq", self.mem, at)
                need(self.in_data(off) or not size, "a relocation in the code")
                kind = info & 0xFFFFFFFF
                if kind in (1027, 1032) and self.in_data(add):
                    add += d
                elif kind in (257, 1025) and not info >> 32 and self.in_data(add):
                    add += d
                struct.pack_into("<QQq", self.mem, at, off + d, info, add)
        if 36 in dyn and not self.packed:   # addresses, with the values already in place
            places, starts = self._relr_places(dyn)
            for at in starts:
                struct.pack_into("<Q", self.mem, at, struct.unpack_from("<Q", self.mem, at)[0] + d)
            for va in places:
                v, = struct.unpack_from("<Q", self.data, self._dat(va))
                if self.in_data(v):
                    struct.pack_into("<Q", self.data, self._dat(va), v + d)
        if 6 in dyn:
            for i in range(self._symbol_count(dyn)):
                at = dyn[6] + 24 * i
                info, _, shndx, value = struct.unpack_from("<BBHQ", self.mem, at + 4)
                if shndx and shndx != 0xFFF1 and info & 15 != 6 and self.in_data(value):
                    struct.pack_into("<Q", self.mem, at + 8, value + d)
        self._fixed = set()
        for p in self.ph:
            if p[0] == PT_EH_FRAME and p[5]:
                self._exceptions(p[3])
        if self.in_data(self.entry):
            self.entry += d

    def _symbol_count(self, dyn):
        if 4 in dyn:
            return struct.unpack_from("<II", self.mem, dyn[4])[1]
        h = dyn.get(0x6FFFFEF5)
        need(h is not None, "symbols without a hash table")
        nb, first, bloom, _ = struct.unpack_from("<IIII", self.mem, h)
        buckets = h + 16 + 8 * bloom
        last = max(struct.unpack_from(f"<{nb}I", self.mem, buckets), default=0)
        if last < first:
            return first
        chain = buckets + 4 * nb
        while not struct.unpack_from("<I", self.mem, chain + 4 * (last - first))[0] & 1:
            last += 1
        return last + 1

    def _exceptions(self, hdr):
        r = Reader(self.mem, hdr)
        need(r.u8() == 1, "an unknown exception index")
        enc = r.u8()
        r.u8(), r.u8()
        at = r.encoded(enc)[2]
        cies = {}
        while at + 4 <= self.code_end:
            size, = struct.unpack_from("<I", self.mem, at)
            if not size:
                break
            need(size < 0xFFFFFFF0, "a large exception table")
            body, end = at + 4, at + 4 + size
            ident, = struct.unpack_from("<I", self.mem, body)
            r = Reader(self.mem, body + 4)
            if ident == 0:
                ver = r.u8()
                aug = b""
                while c := r.u8():
                    aug += bytes([c])
                r.uleb(), r.sleb()
                r.u8() if ver == 1 else r.uleb()
                fde, lsda = 0, 0xFF
                if aug[:1] == b"z":
                    r.uleb()
                    for c in aug[1:]:
                        if c == ord("P"):
                            where, n, target = r.encoded(r.u8())
                            if target and self.in_data(target):
                                self._fix32(where, n)
                        elif c == ord("L"):
                            lsda = r.u8()
                        elif c == ord("R"):
                            fde = r.u8()
                cies[at] = (fde, lsda, aug[:1] == b"z")
            else:
                fde, lsda, has = cies[body - ident]
                r.encoded(fde)
                r.encoded(fde & 15)
                if has:
                    r.uleb()
                    if lsda != 0xFF:
                        t = r.encoded(lsda)[2]
                        if t:
                            self._catch_types(t)
            at = end

    def _catch_types(self, at):
        """The types a function catches: a table that is filled backwards, whose length only the entries that use it tell."""
        if at in self._fixed:
            return
        self._fixed.add(at)
        r = Reader(self.mem, at)
        r.encoded(r.u8())
        enc = r.u8()
        if enc == 0xFF:
            return
        off = r.uleb()
        base = r.at + off
        cs = r.u8()
        actions = r.uleb() + r.at
        firsts = set()
        while r.at < actions:
            r.encoded(cs), r.encoded(cs), r.encoded(cs)
            a = r.uleb()
            if a:
                firsts.add(a - 1)
        most, seen = 0, set()
        todo = list(firsts)
        while todo:
            o = todo.pop()
            if o in seen:
                continue
            seen.add(o)
            q = Reader(self.mem, actions + o)
            f = q.sleb()
            here = q.at
            nxt = q.sleb()
            if nxt:
                todo.append(here + nxt - actions)
            if f > 0:
                most = max(most, f)
            elif f < 0:
                q = Reader(self.mem, base - f - 1)
                while i := q.uleb():
                    most = max(most, i)
        n = Reader.SIZES[enc & 15]
        for i in range(1, most + 1):
            where, size, target = Reader(self.mem, base - i * n).encoded(enc)
            if target and self.in_data(target):
                need(enc & 0x70 == 0x10, "exception types that are not self-relative")
                self._fix32(where, size)

    # ---- stubs

    def _stubs(self):
        code, start = [], self.stubs
        pc = lambda: start + 4 * len(code)
        code += [adrp(9, start + 4 * i, self.manifest) if w == NOP else w for i, w in enumerate(TRAMPOLINE)]
        for va, kind, reg in self.sites:
            struct.pack_into("<I", self.mem, va, branch(va, pc()))
            if kind == "svc":
                self.counts["svc"] += 1
                code.append(0xA9BF7BFD)                                     # stp x29, x30, [sp, #-16]!
                code.append(branch(pc(), start, link=True))
                code.append(0xA8C17BFD)                                     # ldp x29, x30, [sp], #16
            elif kind == "ctr":
                code.append(0xD2800000 | (CTR_EL0 & 0xFFFF) << 5 | reg)     # movz, movk
                code.append(0xF2A00000 | (CTR_EL0 >> 16) << 5 | reg)
            else:
                self.counts["tls"] += 1
                a, b = [r for r in (16, 17, 15) if r != reg][:2]
                code.append(0xA9BF03E0 | b << 10 | a)                       # stp xA, xB, [sp, #-16]!
                code.append(adrp(a, pc(), self.manifest))
                code.append(0xF9400000 | (SLOT_TPOFF // 8) << 10 | a << 5 | a)
                code.append(0xD53BD060 | b)                                 # mrs xB, tpidrro_el0
                code.append(0x927DF000 | b << 5 | b)                        # and xB, xB, #~7
                code.append((0xF8606800 if kind == "get" else 0xF8206800) | a << 16 | b << 5 | reg)
                code.append(0xA8C103E0 | b << 10 | a)                       # ldp xA, xB, [sp], #16
            code.append(branch(pc(), va + 4))
        checked = {}                        # one check-and-jump per register: ldr wzr, [xN]; br xN
        for va, link, reg in self.jumps:
            if reg not in checked:
                checked[reg] = pc()
                code += [0xB940001F | reg << 5, 0xD61F0000 | reg << 5]
            struct.pack_into("<I", self.mem, va, branch(va, checked[reg], link))   # bl leaves the same return address as blr
        self.counts["jump"] = len(self.jumps)

        d = self.delta
        self.mem += bytes(start - len(self.mem))
        self.mem += struct.pack(f"<{len(code)}I", *code)
        if self.packed:
            self.mem += bytes(self.tables - len(self.mem))
            rela = len(self.mem)
            for e in self.extra:
                self.mem += struct.pack("<QQq", *e)
            relr = len(self.mem)
            self.mem += struct.pack(f"<{len(self.relr_words)}Q", *self.relr_words)
            self.dynamic = [e for e in self.dynamic if e[0] not in (0x60000011, 0x60000012, 9, 35, 36, 37)]
            self.dynamic += [(7, rela), (8, relr - rela), (9, 24), (36, relr), (35, len(self.mem) - relr), (37, 8)]
        need(len(self.mem) <= self.manifest, "the stubs do not fit")
        self.mem += bytes(self.manifest - len(self.mem))

        # Headers for the image as it is now: a file whose offsets are its addresses, with one segment of each kind.
        data_end = self.data_at + len(self.data) if self.moving else self.manifest + PAGE
        new, done = [], 0
        for t, fl, off, va, pa, fs, ms, al in self.ph:
            if t == PT_LOAD:
                done += 1
                if done == 1:
                    new.append((PT_LOAD, 5, 0, 0, 0, self.manifest, self.manifest, PAGE))
                elif done == 2:
                    m = self.manifest
                    hi = self.data_hi + d if self.moving else m + PAGE
                    new.append((PT_LOAD, 6, m, m, m, data_end - m, hi - m, PAGE))
                else:
                    new.append((0, 0, 0, 0, 0, 0, 0, 0))
                continue
            if ms and self.in_data(va) and t != PT_STACK:
                va += d
            if t == PT_DYNAMIC and self.packed:             # it grew, so it gets a new place, behind the manifest
                va, fs = self.manifest + 256, 16 * (len(self.dynamic) + 1)
                ms, al = fs, 8
            new.append((t, fl, va, va, va, fs, ms, al))
        need(done >= 2, "a file with a single segment")
        for i, p in enumerate(new):
            struct.pack_into("<IIQQQQQQ", self.mem, 64 + 56 * i, *p)
        # HarmonyOS's linker reads the names of the libraries a file needs before it maps it, and finds them as a section.
        dyn = dict(self.dynamic)
        sections = self.manifest + PAGE - 256 if 5 in dyn and 10 in dyn else 0
        struct.pack_into("<QQQ", self.mem, 24, self.entry, 64, sections)
        struct.pack_into("<HHH", self.mem, 58, 64 if sections else 0, 2 if sections else 0, 0)

        man = bytearray(PAGE)
        struct.pack_into("<QQQqQQQQQQQ", man, 0, MAGIC, 0, 0, -self.manifest, self.entry, 64, len(new), self.span,
                         self.manifest, int(self.has_interp), len(self.raw))
        if sections:
            struct.pack_into("<IIQQQQIIQQ", man, PAGE - 256 + 64, 0, 3, 2, dyn[5], dyn[5], dyn[10], 0, 0, 1, 0)
        if self.packed:
            need(256 + 16 * (len(self.dynamic) + 1) <= PAGE - 256, "a very long dynamic table")
            for i, e in enumerate(self.dynamic):
                struct.pack_into("<QQ", man, 256 + 16 * i, *e)
        self.w = man + bytes(self.data_at - self.manifest - PAGE) + self.data


def macho(img, name, platform):
    """Wrap an image as a dylib. Its address 0 lands on the page after the Mach-O header."""
    base = PAGE
    slots = base + img.manifest
    linkedit = base + img.span
    segs = [("__TEXT", 0, PAGE, None, 5), ("__HOS_X", base, img.manifest, bytes(img.mem), 5),
            ("__HOS_W", slots, img.span - img.manifest, bytes(img.w), 3)]
    nseg = len(segs) + 1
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
    root = b"\0\x01" + symbol + b"\0"
    trie = root + bytes([len(root) + 1]) + bytes([len(term)]) + term + b"\0"
    trie += bytes(-len(trie) % 8)
    strtab = b" \0" + symbol + b"\0"
    strtab += bytes(-len(strtab) % 8)

    files, off = [], 0
    for sname, va, vsize, blob, prot in segs:
        n = PAGE if blob is None else up(len(blob))
        files.append((sname, va, vsize, off, n, prot))
        off += n
    nlist = struct.pack("<IBBHQ", 2, 0x0F, 2, 0, slots)     # external, defined in section 2
    le = fixups + trie + nlist + strtab
    o_trie = off + len(fixups)
    o_sym = o_trie + len(trie)
    o_str = o_sym + len(nlist)

    cmds = []
    for sname, va, vsize, foff, fsize, prot in files + [("__LINKEDIT", linkedit, up(len(le)), off, len(le), 1)]:
        # Signing tools find the room left after the load commands by looking for the first section, so there has to be one.
        sect = b""
        if sname == "__HOS_X":
            sect = struct.pack("<16s16sQQ8I", b"__code", b"__HOS_X", va, vsize, foff, 14, 0, 0, 0x80000400, 0, 0, 0)
        elif sname == "__HOS_W":
            sect = struct.pack("<16s16sQQ8I", b"__manifest", b"__HOS_W", va, 88, foff, 3, 0, 0, 0, 0, 0, 0)
        elif sname == "__TEXT":
            sect = struct.pack("<16s16sQQ8I", b"__mark", b"__TEXT", PAGE - 16, 16, PAGE - 16, 2, 0, 0, 0, 0, 0, 0)
        cmds.append(struct.pack("<II16sQQQQiiII", 0x19, 72 + len(sect), sname.encode(), va, vsize, foff, fsize, prot, prot,
                                len(sect) // 80, 0) + sect)

    def dylib(cmd, path):
        p = path.encode() + b"\0"
        p += bytes(-(24 + len(p)) % 8)
        return struct.pack("<IIIIII", cmd, 24 + len(p), 24, 2, 0x10000, 0x10000) + p
    cmds.append(dylib(0xD, f"@rpath/{name}.framework/{name}"))
    cmds.append(struct.pack("<IIII", 0x80000034, 16, off, len(fixups)))
    cmds.append(struct.pack("<IIII", 0x80000033, 16, o_trie, len(trie)))
    cmds.append(struct.pack("<IIIIII", 0x2, 24, o_sym, 1, o_str, len(strtab)))
    cmds.append(struct.pack("<20I", 0xB, 80, 0, 0, 0, 1, 1, 0, *([0] * 12)))
    digest = bytearray(hashlib.sha256(img.raw + name.encode() + platform.encode()).digest()[:16])
    digest[6], digest[8] = digest[6] & 15 | 0x50, digest[8] & 63 | 128
    cmds.append(struct.pack("<II", 0x1B, 24) + bytes(digest))
    pid, minos = PLATFORMS[platform]
    major, minor = map(int, minos.split("."))
    cmds.append(struct.pack("<IIIIII", 0x32, 24, pid, major << 16 | minor << 8, major << 16 | minor << 8, 0))
    cmds.append(dylib(0xC, "/usr/lib/libSystem.B.dylib"))
    lc = b"".join(cmds)
    head = struct.pack("<IIIIIIII", 0xFEEDFACF, 0x0100000C, 0, 6, len(cmds), len(lc), 0x00100085, 0) + lc
    out = bytearray(head + bytes(PAGE - len(head)))
    for (_, _, _, blob, _), (_, _, _, _, n, _) in zip(segs[1:], files[1:]):
        out += blob + bytes(n - len(blob))
    return bytes(out + le)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("elf")
    ap.add_argument("out")
    ap.add_argument("--name", default="HarmonyProgram")
    ap.add_argument("--platform", choices=PLATFORMS, default="ios")
    ap.add_argument("--image", help="also write the ELF image as programs will see it, for checking")
    a = ap.parse_args()
    try:
        img = Image(open(a.elf, "rb").read())
        out = macho(img, a.name, a.platform)
    except Unsupported as e:
        sys.exit(f"elf2dylib: {a.elf}: {e}")
    with open(a.out, "wb") as f:
        f.write(out)
    if a.image:
        with open(a.image, "wb") as f:
            f.write(img.mem + img.w)
    c = img.counts
    print(f"{a.out}: {len(out)} bytes; data moved by {img.delta:#x}, {c['data']} references to it corrected; "
          f"{c['svc']} system calls, {c['tls']} thread-register uses, {c['jump']} jumps")


if __name__ == "__main__":
    main()
