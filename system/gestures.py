"""With its three buttons on, OpenHarmony's home screen (SceneBoard) leaves the swipes for back and home on too. This turns them off while the buttons
are on, and on again when a person chooses gestures in Settings. Four small functions of its program code are changed in place: what they wrote to
the log makes room.
Also a start of SceneBoard that takes long: when it learns only after the lock screen is drawn that there is no password, the lock screen opens itself for a
swipe. The stock one stayed as it was, and a swipe then led to a page for the password that shows nothing.
The back button itself goes the way of the swipe: it is a key that SceneBoard hears and hands to the swipe's code, but only while the swipe is on. That
condition goes away, for the key alone.
gestures.py SCENEBOARD.hap CHANGED"""
import bisect
import struct
import sys

import buttons

NAVIBAR, MANAGER = "/NAVIBarViewModel&", "/FloatingNavigationManager&"
BACK, HOME = "/systemscene/SCBGestureBack&", "/systemscene/SCBGestureNavBar&"
SPOTS = {(MANAGER, "#~@0>#setSwitchStatus"): 42, (NAVIBAR, "#~@0>@3*#^4"): 50, (BACK, "#~@0>@1*#^1"): 80, (HOME, "#~@0>@3*#"): 80}    # and how many bytes lead up to the end of the log line
ON = "isFloatingNavShow"                    # our note in the global object: the three buttons are on
LOG, GESTURES = " FloatingNavSwitchChangeCallBack", "SCBGestureManager"


class Code:
    """The parts of OpenHarmony's .abc format that are needed here."""
    def __init__(self, d):
        self.d = d
        h = struct.unpack_from("<13I", d, 8)
        self.foreign, self.classes = (h[3], h[3] + h[4]), (h[5], h[6])
        self.regions = [struct.unpack_from("<10I", d, h[12] + 40 * i) for i in range(h[11])]

    def u32(self, at):
        return struct.unpack_from("<I", self.d, at)[0]

    def number(self, at):
        r = shift = 0
        while True:
            b = self.d[at]
            r, shift, at = r | (b & 127) << shift, shift + 7, at + 1
            if b < 128:
                return r, at

    def string(self, at):
        _, at = self.number(at)
        end = self.d.index(b"\0", at)
        return self.d[at:end].decode("utf-8", "replace"), end + 1

    def methods(self):
        """class, name, where it is, where its code is"""
        for c in range(self.classes[0]):
            at = self.u32(self.classes[1] + 4 * c)
            if self.foreign[0] <= at < self.foreign[1]:
                continue
            cls, at = self.string(at)
            _, at = self.number(at + 4)
            fields, at = self.number(at)
            count, at = self.number(at)
            while tag := self.d[at]:
                if tag == 1:
                    n, at = self.number(at + 1)
                    at += 2 * n
                else:
                    at += 2 if tag == 2 else 5
            at += 1
            for _ in range(fields):
                _, at = self.number(at + 8)
                while tag := self.d[at]:
                    at = self.number(at + 1)[1] if tag == 1 else at + 5
                at += 1
            for _ in range(count):
                here, name, code = at, self.string(self.u32(at + 4))[0], 0
                _, at = self.number(at + 8)
                while tag := self.d[at]:
                    if tag == 1:
                        code = self.u32(at + 1)
                    at += 2 if tag == 2 else 5
                at += 1
                yield cls, name, here, code


def no_password(d):
    """BouncerVm.noPwdRecovery, which runs when there is no password: after what it did before, it tells the lock screen to unlock, as after a known face."""
    code, spots = Code(d), {}
    for cls, name, here, at in code.methods():
        if "/screenlock/viewmodel/BouncerVm&" in cls and name in ("#~@0>#noPwdRecovery", "#~@0>#onFaceVerifySuccess", "#~@0>#exitBouncerPage"):
            for _ in range(4):
                _, at = code.number(at)
            spots[name[6:]] = at, bisect.bisect_right([r[0] for r in code.regions], here)
    if len(spots) != 3 or len({region for _, region in spots.values()}) != 1:
        raise SystemExit(f"the lock screen is not as expected: {spots}")
    here, face, leave = (spots[name][0] for name in ("noPwdRecovery", "onFaceVerifySuccess", "exitBouncerPage"))
    old, unlock = bytes(d[here:here + 108]), bytearray(d[leave + 102:leave + 138])
    if old[27] != 0x60 or old[64] != 0x51 or old[65] != 43 or old[98] != 0x60 or old[107] != 0x65 or unlock[0] != 0x60 or d[face + 57] != 0x42:
        raise SystemExit("the lock screen's functions are not as expected")
    unlock[1] = old[28]                                     # "this" is held elsewhere in this function
    unlock[24:28] = d[face + 57:face + 61]                  # UNLOCK_SILENCE in place of BACK_TO_MAIN_PAGE
    for at, slot in ((2, 0), (8, 2), (24, 15), (32, 17)):   # numbers of the engine's notes, which are those of what goes away
        unlock[at + 1] = slot
    new = old[27:65] + bytes([11]) + old[98:107] + unlock + b"\x65"
    d[here:here + 108] = new + b"\x65" * (108 - len(new))


def back_button(d):
    """SCBGestureBackViewModel.registerPcKeyCallback(key, enabled): enabled is taken for true."""
    code = Code(d)
    found = [at for cls, name, _, at in code.methods() if "/SCBGestureBackViewModel&" in cls and name == "#~@0>#registerPcKeyCallback"]
    if len(found) != 1:
        raise SystemExit(f"what hears the back button was found {len(found)} times")
    registers, at = code.number(found[0])
    for _ in range(3):
        _, at = code.number(at)
    test = d.find(bytes([0x60, registers + 4, 0xFB, 0x13]), at, at + 100)       # if (enabled)
    if test < 0:
        raise SystemExit("what hears the back button is not as expected")
    d[test:test + 2] = b"\x02\xd5"                         # true, and nothing


def change(d):
    no_password(d)
    back_button(d)
    code = Code(d)
    spots = {}
    for cls, name, here, at in code.methods():
        for key in SPOTS:
            if name == key[1] and key[0] in cls:
                if key in spots:
                    raise SystemExit(f"{key} was found twice")
                registers, at = code.number(at)
                for _ in range(3):
                    _, at = code.number(at)
                spots[key] = here, registers, at
    if len(spots) != len(SPOTS):
        raise SystemExit(f"SceneBoard is not as expected: only {list(spots)}")
    region = {bisect.bisect_right([r[0] for r in code.regions], here) - 1 for here, _, _ in spots.values()}
    if len(region) != 1:
        raise SystemExit("the functions no longer share one table of names")
    # A function names a text by its place in the table of its region.
    table = {}
    for n, r in enumerate(code.regions):
        for i in range(r[4]):
            to = code.u32(r[5] + 4 * i)
            if to in table:
                continue
            for text in (ON, LOG, GESTURES, "setGestureNavigationEnable"):
                head = bytearray(text.encode())
                if d[to:to + len(head) + 2] == bytes([len(text) << 1 | 1 & 1, *head, 0]) or d[to:to + len(head) + 3] == bytes([(len(text) << 1 | 1) & 127 | 128, (len(text) << 1 | 1) >> 7, *head, 0]):
                    table[n, text] = i, to
    here = region.pop()
    gestures = next(to for (_, text), (_, to) in table.items() if text == GESTURES)
    if (here, GESTURES) not in table:                       # the text of the log line that goes away gives up its place
        spare = table[here, LOG][0]
        struct.pack_into("<I", d, code.regions[here][5] + 4 * spare, gestures)
        table[here, GESTURES] = spare, gestures
    name = {text: struct.pack("<H", i) for (n, text), (i, _) in table.items() if n == here}

    def put(key, words):
        """words: bytes, or a label (str) of its own, or ("jump", label): jump if the last value is true"""
        _, _, at = spots[key]
        room, out, labels, jumps = SPOTS[key], bytearray(), {}, []
        for w in words:
            if isinstance(w, str):
                labels[w] = len(out)
            elif isinstance(w, tuple):
                jumps.append((len(out), w[1]))
                out += b"\x51\0"
            else:
                out += w
        for j, label in jumps:
            out[j + 1] = labels[label] - j
        if len(out) + 2 > room:
            raise SystemExit(f"{key}: no room")
        out += bytes([0x4D, room - len(out)]) + b"\xd5" * (room - len(out) - 2)      # over the rest, which does nothing
        d[at:at + len(out)] = out

    def lda(v): return bytes([0x60, v])
    def sta(v): return bytes([0x61, v])
    def get(slot, text): return bytes([0x42, slot]) + name[text]
    globe, true, false = b"\x6d", b"\x02", b"\x03"
    def is_false(slot): return bytes([0xFB, 0x14, slot])

    _, n, _ = spots[MANAGER, "#~@0>#setSwitchStatus"]       # globalThis.isFloatingNavShow = on
    put((MANAGER, "#~@0>#setSwitchStatus"), [globe, sta(0), lda(n + 3), bytes([0x43, 0]) + name[ON] + bytes([0])])
    # When that changes, everybody who listens to the gestures is told again: globalThis.SCBGestureManager?.setGestureNavigationEnable("isFloatingNavShow", true, true)
    put((NAVIBAR, "#~@0>@3*#^4"), [globe, get(0, GESTURES), sta(0), is_false(6), ("jump", "end"), lda(0), get(2, "setGestureNavigationEnable"), sta(1),
                                   b"\x3e" + name[ON], sta(2), true, sta(3), lda(1), bytes([0x30, 4, 0, 2, 3, 3]), "end"])
    for key in ((BACK, "#~@0>@1*#^1"), (HOME, "#~@0>@3*#")):    # those two listen: enabled = enabled && !globalThis.isFloatingNavShow
        n = spots[key][1]
        put(key, [globe, get(0, ON), is_false(2), ("jump", "end"), false, sta(n + 3), "end"])


if __name__ == "__main__":
    buttons.main(sys.argv[1], sys.argv[2], change)
