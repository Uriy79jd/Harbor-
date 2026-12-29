"""One OpenHarmony program or library (an arm64 ELF file), made ready to run inside an iPhone app.

The machine code stays OpenHarmony's own. iOS runs only code that was signed beforehand, in place, on 16 KiB pages that are never writable,
and OpenHarmony's files are laid out for 4 KiB pages with code and data side by side. So, ahead of time:

  * Writable data moves up to the next 16 KiB page behind the code, and every reference to it follows.
  * An instruction that needs OpenHarmony's kernel, or that iOS answers differently, becomes a jump to a few instructions behind the code.

What comes out is again an ELF image, with two segments, and OpenHarmony's own dynamic linker loads it like any other file:

    0 ........................ code_size ................. span
    headers, constants, code, | data as it starts out, zeroed data
    added instructions        |
"""
import struct
import numpy as np

PAGE = 0x4000
LOAD, DYNAMIC, INTERP, NOTE, PHDR, TLS, EH_FRAME, STACK, RELRO = 1, 2, 3, 4, 6, 7, 0x6474E550, 0x6474E551, 0x6474E552
DT_ADDRESSES = {3, 4, 5, 6, 7, 12, 13, 17, 23, 25, 26, 32, 36, 0x6FFFFEF5, 0x6FFFFFF0, 0x6FFFFFFC, 0x6FFFFFFE}
RELATIVE = 1027

# Where a thread finds what the added instructions need: byte offsets from the thread register's base. On Apple systems these are three
# of the slots that pthread keys stand for; the kernel claims exactly those three (kernel/port_apple.c). On Linux they are in our own TLS.
APPLE = dict(name="apple", base=0xD53BD060, mask=True, tls=508 * 8, entry=509 * 8, x18=507 * 8)
LINUX = dict(name="linux", base=0xD53BD040, mask=False, tls=16, entry=24, x18=40)
CTR = 0x320E83E0                            # mov w0, #0x00040004: lines of 64 bytes in both caches


class Unsupported(Exception):
    pass


def need(ok, why):
    if not ok:
        raise Unsupported(why)


def up(x, a=PAGE):
    return (x + a - 1) & ~(a - 1)


def signed(v, bits):
    return v - (1 << bits) if v >> (bits - 1) & 1 else v


def b(at, to, link=False):
    d = to - at
    need(-(1 << 27) <= d < 1 << 27, "a jump does not reach")
    return (0x94000000 if link else 0x14000000) | (d >> 2) & 0x3FFFFFF


def adrp(reg, at, to):
    d = (to >> 12) - (at >> 12)
    need(-(1 << 20) <= d < 1 << 20, "an address is out of reach")
    return 0x90000000 | (d & 3) << 29 | (d >> 2 & 0x7FFFF) << 5 | reg


class Numbers:
    """The variable-length numbers that packed relocations and exception tables are made of."""

    def __init__(self, mem, at):
        self.m, self.at = mem, at

    def byte(self):
        self.at += 1
        return self.m[self.at - 1]

    def uleb(self):
        v = s = 0
        while True:
            c = self.byte()
            v |= (c & 127) << s
            s += 7
            if c < 128:
                return v

    def sleb(self):
        v = s = 0
        while True:
            c = self.byte()
            v |= (c & 127) << s
            s += 7
            if c < 128:
                return v - (1 << s) if c & 64 else v

    def pointer(self, enc):
        """(where it is written, bytes, the address meant); bytes is 0 for the variable-length kinds."""
        at, kind = self.at, enc & 15
        if enc == 0xFF:
            return at, 0, 0
        if kind in (1, 9):
            return at, 0, self.uleb() if kind == 1 else self.sleb()
        n = {0: 8, 2: 2, 3: 4, 4: 8, 10: 2, 11: 4, 12: 8}[kind]
        v = int.from_bytes(self.m[at:at + n], "little", signed=kind >= 8)
        self.at += n
        return at, n, v + (at if v and enc & 0x70 == 0x10 else 0)


def is_program(head):
    """Something the dynamic linker can load, as opposed to kernel objects and ArkCompiler's own files."""
    return len(head) >= 20 and head[:6] == b"\x7fELF\2\1" and head[16:20] == b"\3\0\xb7\0"


class Image:
    def __init__(self, raw, target):
        self.t = target
        need(is_program(raw), "not an arm64 program or library")
        phoff, shoff = struct.unpack_from("<QQ", raw, 32)
        phnum, shsize, shnum = struct.unpack_from("<HHH", raw, 56)
        need(phoff == 64, "an unusual layout")
        self.ph = [list(struct.unpack_from("<IIQQQQQQ", raw, phoff + 56 * i)) for i in range(phnum)]
        loads = [p for p in self.ph if p[0] == LOAD and p[6]]
        code, data = [p for p in loads if not p[1] & 2], [p for p in loads if p[1] & 2]
        need(code and min(p[3] for p in code) == 0, "an unusual layout")
        need(not any(p[1] & 1 for p in data), "memory that is writable and executable")
        self.code_end = max(p[3] + p[6] for p in code)
        self.d0 = min((p[3] for p in data), default=up(self.code_end, 4096)) & ~4095
        self.d1 = max((p[3] + p[6] for p in data), default=self.d0)
        self.d1_file = max((p[3] + p[5] for p in data), default=self.d0)
        need(self.d0 >= up(self.code_end, 4096), "data below code")
        # What lay on a page of its own must do so afterwards: the web engine ends when a part of its data that it locks does not begin with a page.
        self.lead = self.d0 % PAGE if self.d1 > self.d0 else 0
        self.old = bytearray(self.d1)                       # as it would be in memory, before anything moves
        for p in loads:
            self.old[p[3]:p[3] + p[5]] = raw[p[2]:p[2] + p[5]]
        self.text = []                                      # where instructions are
        for i in range(shnum if shoff and shoff + shsize * shnum <= len(raw) else 0):
            _, kind, flags, addr, _, size = struct.unpack_from("<IIQQQQ", raw, shoff + shsize * i)
            if kind == 1 and flags & 4 and size:
                self.text.append((addr, addr + (size & ~3)))
        if not self.text:
            self.text = [(p[3], p[3] + (p[6] & ~3)) for p in code if p[1] & 1]
        self.dyn = {}
        for p in self.ph:
            if p[0] == DYNAMIC:
                self.dyn_at, self.dyn_n = p[3], p[6] // 16
                for i in range(self.dyn_n):
                    tag, val = struct.unpack_from("<qQ", self.old, p[3] + 16 * i)
                    if not tag:
                        break
                    self.dyn.setdefault(tag, val)
        self.added = []                                     # instructions behind the code
        self.added_at = up(self.code_end, 16)
        self.patches = {}
        self.convert()

    # ---- helpers ----

    def in_data(self, v):
        return self.d0 <= v <= self.d1 and self.d1 > self.d0

    def moved(self, v):
        return v + self.shift if self.in_data(v) else v

    def add(self, *words):
        at = self.added_at + 4 * len(self.added)
        self.added += words
        return at

    def u32(self, at):
        return struct.unpack_from("<I", self.old, at)[0]

    # ---- the work ----

    def convert(self):
        self.shift = 0
        table = self.relocations()
        self.code()                                         # what is added does not depend on how far data moves, except for two kinds
        far = up(self.added_at + 4 * len(self.added), 16)
        self.table_at = far
        self.sections_at = far + 24 * len(table)            # the linker looks for the names' table in the list of sections
        self.code_size = up(self.sections_at + 128)
        self.shift = self.code_size + self.lead - self.d0
        mem = self.mem = bytearray(self.old)
        for at, make in self.patches.items():
            struct.pack_into("<I", mem, at, make() if callable(make) else make)
        added = b"".join(struct.pack("<I", w() if callable(w) else w) for w in self.added)
        self.exceptions()
        self.symbols()
        packed = bytearray()
        for off, info, addend in table:
            if info & 0xFFFFFFFF == RELATIVE:
                addend = self.moved(addend)
            packed += struct.pack("<QQq", self.moved(off), info, addend)
        self.relr()
        self.dynamic(len(table))
        self.headers()
        tail = bytearray(self.code_size - self.code_end)
        tail[self.added_at - self.code_end:self.added_at - self.code_end + len(added)] = added
        tail[far - self.code_end:far - self.code_end + len(packed)] = packed
        if 5 in self.dyn:
            names = self.moved(self.dyn[5])
            struct.pack_into("<IIQQQQIIQQ", tail, self.sections_at + 64 - self.code_end, 0, 3, 2, names, names, self.dyn.get(10, 0), 0, 0, 1, 0)
        self.code_bytes = bytes(mem[:self.code_end]) + bytes(tail)
        self.data_bytes = bytes(self.lead) + bytes(mem[self.d0:self.d1_file])
        self.span = up(self.code_size + self.lead + self.d1 - self.d0)
        self.entry = struct.unpack_from("<Q", mem, 24)[0]

    def code(self):
        t, old = self.t, self.old
        entry = [t["base"] | 16] + ([0x927DF210] if t["mask"] else []) + [0xF9400000 | (t["entry"] // 8) << 10 | 16 << 5 | 16, 0xD61F0200]
        self.entry_stub = None
        d0, d1 = self.d0 >> 12, self.d1 >> 12
        for lo, hi in self.text:
            w = np.frombuffer(bytes(old[lo:hi]), dtype="<u4")
            pc = lo + 4 * np.arange(len(w), dtype=np.int64)
            imm = ((w >> 29) & 3).astype(np.int64) | (((w >> 5) & 0x7FFFF).astype(np.int64) << 2)
            imm = np.where(imm >> 20 & 1, imm - (1 << 21), imm)
            if self.d1 > self.d0:
                far = (pc >> 12) + imm
                for i in np.nonzero(((w & 0x9F000000) == 0x90000000) & (far >= d0) & (far <= d1))[0]:
                    at, to, reg = int(pc[i]), int(far[i]) << 12, int(w[i]) & 31
                    self.patches[at] = lambda at=at, to=to, reg=reg: adrp(reg, at, to + self.shift)
                near = pc + imm
                for i in np.nonzero(((w & 0x9F000000) == 0x10000000) & (near >= self.d0) & (near < self.d1))[0]:
                    at, to, reg = int(pc[i]), int(near[i]), int(w[i]) & 31
                    s = self.added_at + 4 * len(self.added)
                    self.add(lambda s=s, to=to, reg=reg: adrp(reg, s, to + self.shift),
                             lambda to=to, reg=reg: 0x91000000 | (to + self.shift & 4095) << 10 | reg << 5 | reg, b(s + 8, at + 4))
                    self.patches[at] = b(at, s)
            for i in np.nonzero(w == 0xD4000001)[0]:        # svc #0
                at = int(pc[i])
                if self.entry_stub is None:
                    self.entry_stub = self.add(*entry)
                s = self.added_at + 4 * len(self.added)
                self.add(0xA9BF7BF0, b(s + 4, self.entry_stub, True), 0xA8C17BF0, b(s + 12, at + 4))
                self.patches[at] = b(at, s)
            # musl's clone leaves the new thread's function and argument just below the new stack. That may be the caller's own (a program
            # started without a stack of its own, as each web page's is), and there the jump above pushes its two registers. So 16 lower.
            for i in np.nonzero(w[:-14] == 0xA9BF0C20)[0]:              # stp x0, x3, [x1, #-16]!
                back = i + np.nonzero(w[i:i + 14] == 0xA8C103E1)[0]     # ldp x1, x0, [sp], #16
                if len(back) and 0xD4000001 in w[i:back[0]]:
                    self.patches[int(pc[i])], self.patches[int(pc[back[0]])] = 0xA9BE0C20, 0xA8C203E1
            for i in np.nonzero((w & 0xFFC00000) == 0xD5000000)[0]:     # system registers
                at, word = int(pc[i]), int(w[i])
                reg, which = word & 31, word & 0xFFFFFFE0
                s = self.added_at + 4 * len(self.added)
                if which == 0xD53BD040:                     # reading the thread register
                    words = [t["base"] | reg] + ([0x927DF000 | reg << 5 | reg] if t["mask"] else []) + [0xF9400000 | (t["tls"] // 8) << 10 | reg << 5 | reg]
                elif which == 0xD51BD040:                   # setting it
                    k = 17 if reg == 16 else 16
                    words = [0xF81F0FE0 | k, t["base"] | k] + ([0x927DF000 | k << 5 | k] if t["mask"] else []) + \
                            [0xF9000000 | (t["tls"] // 8) << 10 | k << 5 | reg, 0xF84107E0 | k]
                elif which == 0xD53B0020:                   # the shape of the caches
                    self.patches[at] = CTR | reg
                    continue
                elif which & 0xFFFF0000 == 0xD5380000:      # what kind of processor: Linux answers for the kernel, and "nothing special" is allowed
                    self.patches[at] = 0xD2800000 | reg
                    continue
                else:
                    continue
                self.add(*words)
                self.add(b(s + 4 * len(words), at + 4))
                self.patches[at] = b(at, s)

    def relocations(self):
        d, out = self.dyn, []
        if 7 in d:
            out += [struct.unpack_from("<QQq", self.old, d[7] + 24 * i) for i in range(d.get(8, 0) // 24)]
        if 0x60000011 in d:                                 # "APS2": groups that share what they have in common
            need(self.old[d[0x60000011]:d[0x60000011] + 4] == b"APS2", "relocations packed in an unknown way")
            r = Numbers(self.old, d[0x60000011] + 4)
            count, off, addend = r.sleb(), r.sleb(), 0
            while count > 0:
                n, flags = r.sleb(), r.sleb()
                step = r.sleb() if flags & 2 else 0
                info = r.sleb() if flags & 1 else 0
                if flags & 12 == 12:
                    addend += r.sleb()
                elif not flags & 8:
                    addend = 0
                for _ in range(n):
                    off += step if flags & 2 else r.sleb()
                    if not flags & 1:
                        info = r.sleb()
                    if flags & 8 and not flags & 4:
                        addend += r.sleb()
                    out.append((off, info & (1 << 64) - 1, addend if flags & 8 else 0))
                count -= n
        return out

    def relr(self):
        d, mem = self.dyn, self.mem
        table, size = d.get(36, 0), d.get(35, 0)
        where = 0
        def fix(at):
            v, = struct.unpack_from("<Q", self.old, at)
            if self.in_data(v):
                struct.pack_into("<Q", mem, at, v + self.shift)
        for i in range(table, table + size, 8):
            v, = struct.unpack_from("<Q", self.old, i)
            if not v & 1:
                struct.pack_into("<Q", mem, i, self.moved(v))
                fix(v)
                where = v + 8
            else:
                for k in range(63):
                    if v >> (k + 1) & 1:
                        fix(where + 8 * k)
                where += 63 * 8

    def symbols(self):
        d = self.dyn
        if 6 not in d:
            return
        end = d.get(5, 0) if d.get(5, 0) > d[6] else 0
        n = 0
        if 4 in d:
            n = self.u32(d[4] + 4)
        elif 0x6FFFFEF5 in d:                               # count them by walking the hash table to its last chain
            h = d[0x6FFFFEF5]
            buckets, first, bloom, _ = struct.unpack_from("<IIII", self.old, h)
            at = h + 16 + 8 * bloom
            last = max(struct.unpack_from(f"<{buckets}I", self.old, at), default=0)
            n = first
            if last >= first:
                chain = at + 4 * buckets
                while not self.u32(chain + 4 * (last - first)) & 1:
                    last += 1
                n = last + 1
        for i in range(n):
            at = d[6] + 24 * i
            _, info, _, shndx, value, _ = struct.unpack_from("<IBBHQQ", self.old, at)
            if shndx and shndx != 0xFFF1 and info & 15 != 6 and self.in_data(value):
                struct.pack_into("<Q", self.mem, at + 8, value + self.shift)

    def exceptions(self):
        """Exception tables name, by distance, a few things in data: the handler function's and the exception types' addresses."""
        header = next((p for p in self.ph if p[0] == EH_FRAME), None)
        if not header or not header[6]:
            return
        r = Numbers(self.old, header[3])
        version, frame_enc, count_enc, table_enc = (r.byte() for _ in range(4))
        if version != 1:
            return
        _, _, frame = r.pointer(frame_enc)
        done, kinds = set(), {}

        def fix(at, n, to):
            if at not in done and n and self.in_data(to):
                done.add(at)
                need(n in (4, 8), "an exception table in an unknown form")
                v = int.from_bytes(self.old[at:at + n], "little", signed=True) + self.shift
                self.mem[at:at + n] = v.to_bytes(n, "little", signed=True)

        def cie(at):
            r = Numbers(self.old, at + 9)
            aug = b""
            while (c := r.byte()):
                aug += bytes([c])
            r.uleb(), r.sleb(), r.uleb()
            fde, lsda = 0, 0xFF
            if aug[:1] == b"z":
                r.uleb()
                for c in aug[1:]:
                    if c == ord("R"):
                        fde = r.byte()
                    elif c == ord("L"):
                        lsda = r.byte()
                    elif c == ord("P"):
                        enc = r.byte()
                        fix(*r.pointer(enc))
            return fde, lsda, aug[:1] == b"z"

        def types(at):
            r = Numbers(self.old, at)
            if (enc := r.byte()) != 0xFF:
                r.pointer(enc)
            kind = r.byte()
            if kind == 0xFF:
                return
            table = r.uleb()
            table += r.at
            r.byte()
            size = r.uleb()
            sites, actions = r.at, r.at + size
            enc, most, seen = self.old[sites - 1], 0, set()
            # The call-site encoding is the byte before its length, which is itself of variable length: read it again from the front.
            q = Numbers(self.old, at)
            if (e := q.byte()) != 0xFF:
                q.pointer(e)
            q.byte(), q.uleb()
            enc = q.byte()
            q.uleb()
            while q.at < actions:
                q.pointer(enc & 15), q.pointer(enc & 15), q.pointer(enc & 15)
                a = q.uleb()
                while a and a not in seen:
                    seen.add(a)
                    v = Numbers(self.old, actions + a - 1)
                    most = max(most, v.sleb())
                    here = v.at
                    step = v.sleb()
                    a = here + step - actions + 1 if step else 0
            n = {0: 8, 2: 2, 3: 4, 4: 8, 10: 2, 11: 4, 12: 8}[kind & 15]
            for i in range(1, most + 1):
                fix(*Numbers(self.old, table - i * n).pointer(kind))

        at, tables = frame, set()
        while at + 4 <= self.code_end:
            size = self.u32(at)
            if not size:
                break
            if size == 0xFFFFFFFF:
                raise Unsupported("a very long exception table")
            back = self.u32(at + 4)
            if back == 0:
                kinds[at] = cie(at)
            else:
                fde, lsda, long = kinds.get(at + 4 - back) or kinds.setdefault(at + 4 - back, cie(at + 4 - back))
                if long and lsda != 0xFF:
                    r = Numbers(self.old, at + 8)
                    r.pointer(fde), r.pointer(fde & 15), r.uleb()
                    _, _, to = r.pointer(lsda)
                    if to and to not in tables:
                        tables.add(to)
                        types(to)
            at += 4 + size

    def dynamic(self, relocations):
        if not self.dyn:
            return
        d, out = self.dyn, []
        for i in range(self.dyn_n):
            tag, val = struct.unpack_from("<qQ", self.old, self.dyn_at + 16 * i)
            if not tag:
                break
            if tag in (7, 8, 9, 0x6FFFFFF9, 0x60000011, 0x60000012):
                continue
            out.append((tag, self.moved(val) if tag in DT_ADDRESSES else val))
        if relocations:
            out += [(7, self.table_at), (8, 24 * relocations), (9, 24)]
        need(len(out) < self.dyn_n, "no room to describe its relocations")
        out += [(0, 0)] * (self.dyn_n - len(out))
        for i, e in enumerate(out):
            struct.pack_into("<qQ", self.mem, self.dyn_at + 16 * i, *e)
        # The table of calls to other libraries has the usual form, and only its places move.
        for i in range(d.get(2, 0) // 24):
            at = d[23] + 24 * i
            off, info, addend = struct.unpack_from("<QQq", self.old, at)
            if info & 0xFFFFFFFF == RELATIVE:
                addend = self.moved(addend)
            struct.pack_into("<QQq", self.mem, at, self.moved(off), info, addend)

    def headers(self):
        out, loads = [], 0
        for p in self.ph:
            p = list(p)
            if p[0] == LOAD:
                loads += 1
                if loads == 1:
                    p = [LOAD, 5, 0, 0, 0, self.code_size, self.code_size, PAGE]
                elif loads == 2 and self.d1 > self.d0:
                    p = [LOAD, 6, self.code_size, self.code_size, self.code_size, self.lead + self.d1_file - self.d0, self.lead + self.d1 - self.d0, PAGE]
                else:
                    p = None
            elif p[6] and self.in_data(p[3]) and p[0] != STACK:
                p[2] = p[3] = p[4] = p[3] + self.shift
            else:
                p[2] = p[3]
            if p:
                out.append(p)
        need(loads >= 2 or self.d1 == self.d0, "no room for a second segment")
        out += [[0] * 8] * (len(self.ph) - len(out))
        for i, p in enumerate(out):
            struct.pack_into("<IIQQQQQQ", self.mem, 64 + 56 * i, *p)
        struct.pack_into("<Q", self.mem, 40, self.sections_at)
        struct.pack_into("<HHH", self.mem, 58, 64, 2, 0)
