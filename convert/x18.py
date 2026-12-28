"""Code that uses register x18. iOS keeps x18 for itself and may clear it at any time; OpenHarmony's own code leaves it alone, except for the ready-made
code of its script engine. There x18 moves to a place in memory, one for each thread: every instruction that names it becomes a jump to a few
instructions which do the same with another register."""
import struct

import numpy as np

X18, SP = 18, 31
D, N, M, A = 0, 5, 16, 10           # where an instruction names its registers


class Unknown(Exception):
    pass


def shape(w):
    """The general registers an instruction names: (places it reads, places it writes, whether it reads or writes memory, or None if it names none)."""
    op = w >> 25 & 15
    if op in (8, 9):                                        # with a constant
        kind = w >> 23 & 7
        if kind in (0, 1):
            return (), (D,), False                          # adr
        if kind == 5:
            return ((D,) if w >> 29 & 3 == 3 else ()), (D,), False      # movk keeps the rest
        if kind == 6:
            return ((N, D) if w >> 29 & 3 == 1 else (N,)), (D,), False  # bfm too
        return ((N, M) if kind == 7 else (N,)), (D,), False
    if op in (10, 11):                                      # jumps
        if w & 0x7E000000 in (0x34000000, 0x36000000):
            return (D,), (), False
        if w & 0xFE000000 == 0xD6000000:
            return (N,), (), False
        if w & 0xFFC00000 == 0xD5000000:
            return ((), (D,), False) if w >> 21 & 1 else ((D,), (), False)
        return (), (), False
    if op & 5 == 5 and op >> 1 & 1 == 0:                    # with registers (op x101)
        kind = w >> 21 & 15
        if w >> 28 & 1 and kind == 2:                       # conditional compare
            return ((N,) if w >> 11 & 1 else (N, M)), (), False
        if w >> 28 & 1 and kind == 6 and w >> 30 & 1:       # with one source
            return (N,), (D,), False
        if w >> 28 & 1 and kind >= 8:
            return (N, M, A), (D,), False
        return (N, M), (D,), False
    if op & 7 == 7:                                         # numbers with a point
        if w & 0x5F200000 == 0x1E200000 and not w & 0xFC00 or w & 0x5F200000 == 0x1E000000:
            what = w >> 16 & 7
            return ((), (D,), False) if what in (0, 1, 4, 5, 6) else ((N,), (), False)
        if w & 0xBFE0FC00 == 0x0E000C00 or w & 0xFFE0FC00 == 0x4E001C00:
            return (N,), (), False
        if w & 0xBFE0FC00 in (0x0E002C00, 0x0E003C00):
            return (), (D,), False
        return (), (), False
    if op & 5 == 4:                                         # memory
        real = not w >> 26 & 1                              # not a number register
        group = w >> 27 & 7
        if group == 3:
            return (), ((D,) if real and w >> 30 != 3 else ()), True
        if group == 5:
            load = w >> 22 & 1
            back = (N,) if w >> 23 & 1 else ()
            two = (D, A) if real else ()
            return ((N,) if load else (N,) + two), (two if load else ()) + back, True
        if group == 7:
            opc = w >> 22 & 3
            if real and opc == 2 and w >> 30 == 3:
                return (N,) + ((M,) if not w >> 24 & 1 and w >> 21 & 1 else ()), (), True          # advice to load soon
            load = opc != 0
            one = (D,) if real else ()
            if w >> 24 & 1:
                return ((N,) if load else (N,) + one), (one if load else ()), True
            if w >> 21 & 1:
                if w >> 10 & 3 != 2:
                    raise Unknown(hex(w))
                return ((N, M) if load else (N, M) + one), (one if load else ()), True
            back = (N,) if w >> 10 & 1 else ()
            return ((N,) if load else (N,) + one), (one if load else ()) + back, True
        if group == 1 and real and w >> 23 & 1 and not w >> 21 & 1:     # load-acquire, store-release
            return ((N,), (D,), True) if w >> 22 & 1 else ((N, D), (), True)
        raise Unknown(hex(w))
    return None


def names(w):
    s = shape(w)
    return s is not None and any(w >> at & 31 == X18 for at in s[0] + s[1])


def b(at, to):
    d = to - at
    if not -(1 << 27) <= d < 1 << 27:
        raise Unknown("too far")
    return 0x14000000 | (d >> 2) & 0x3FFFFFF


def put(w, places, old, new):
    for at in set(places):
        if w >> at & 31 == old:
            w = w & ~(31 << at) | new << at
    return w


def instead(w, at, here, target):
    """What to run in place of w (found at `at`), as words that will lie at `here`."""
    reads, writes, memory = shape(w)
    used = {w >> p & 31 for p in reads + writes}
    in_, out = any(w >> p & 31 == X18 for p in reads), any(w >> p & 31 == X18 for p in writes)
    slot = target["x18"] // 8
    base = lambda r: [target["base"] | r] + ([0x927DF000 | r << 5 | r] if target["mask"] else [])
    load = lambda r, b_: 0xF9400000 | slot << 10 | b_ << 5 | r
    store = lambda r, b_: 0xF9000000 | slot << 10 | b_ << 5 | r
    jump = w & 0x7E000000 in (0x34000000, 0x36000000)
    if w & 0xFE000000 == 0xD6000000:
        raise Unknown("a jump through x18")
    full = {w >> p & 31 for p in writes} - {w >> p & 31 for p in reads} - {X18, SP}
    if in_ and not out and full and not jump:               # a register that gets a new value anyway
        s = min(full)
        return base(s) + [load(s, s), put(w, reads, X18, s), b(here + 4 * len(base(s)) + 8, at + 4)]
    free = [r for r in range(8, 18) if r not in used]
    s, t = free[0], free[1]
    push, pop = 0xA9BF0000 | t << 10 | SP << 5 | s, 0xA8C10000 | t << 10 | SP << 5 | s
    out_ = [push]
    if in_:
        out_ += base(s) + [load(s, s)]
    new = put(w, reads + writes, X18, s)
    addsub = w >> 23 & 63 == 0x22 or w & 0x1FE00000 == 0x0B200000       # where 31 means the stack and not zero
    if (memory or addsub) and N in reads and w >> 5 & 31 == SP:
        if N in writes or addsub and w & 31 == SP:
            raise Unknown("moves the stack")
        out_.append(0x91004000 | SP << 5 | t)               # add t, sp, #16
        new = new & ~(31 << 5) | t << 5
    if jump:
        width, low = (14, 5) if w >> 25 & 1 else (19, 5)
        d = w >> low & (1 << width) - 1
        d = (d - (1 << width) if d >> width - 1 else d) * 4
        out_.append(new & ~((1 << width) - 1 << low) | 3 << low)
        out_ += [pop, b(here + 4 * len(out_) + 4, at + 4)]
        out_ += [pop, b(here + 4 * len(out_) + 4, at + d)]
        return out_
    out_.append(new)
    if out:
        out_ += base(t) + [store(s, t)]
    out_ += [pop, b(here + 4 * len(out_) + 4, at + 4)]
    return out_


def candidates(w):
    """Quickly: words where one of the four places says 18."""
    hit = np.zeros(len(w), dtype=bool)
    for p in (D, N, M, A):
        hit |= (w >> p & 31) == X18
    return np.nonzero(hit)[0]


def rewrite(code, text, target):
    """code with x18 replaced in the parts [low, high) of text; what is added follows behind it."""
    code = bytearray(code)
    added, count = [], 0
    end = len(code)
    for lo, hi in text:
        w = np.frombuffer(bytes(code[lo:hi]), dtype="<u4")
        data = np.isin(w >> 25 & 15, (0, 1, 3))             # no instructions: tables between functions
        for i in candidates(w):
            word = int(w[i])
            if data[i] or not names_or_none(word, data, i):
                continue
            at = lo + 4 * int(i)
            words = instead(word, at, end + 4 * len(added), target)
            struct.pack_into("<I", code, at, b(at, end + 4 * len(added)))
            added += words
            count += 1
    return bytes(code) + struct.pack(f"<{len(added)}I", *added), count


def names_or_none(word, data, i):
    try:
        if not names(word):
            return False
    except Unknown:
        if data[max(0, i - 24):i + 24].any():
            return False
        raise
    return not data[max(0, i - 8):i + 8].any()
