"""The keyboard (FlorisBoard) reaches to the bottom of the screen and leaves 28 free under its keys, for a line that one swipes. Harbor's three buttons
lie there in a bar 70 high (buttons.py), so the lowest row of keys was under them. The keyboard grows and draws by one number, which this changes.
keyboard.py APP CHANGED: APP is FlorisBoard.hap."""
import re
import struct
import sys

import buttons

# the end of its list of measures: 3 for two of them, then load a number and keep it as "gestureBarInset"
ROOM = re.compile(rb"\x62\x03\x00\x00\x00\x61.\x60.\xdc\x12...\x60.\xdc\x14...\x62(\x1c\x00\x00\x00)\xdc\x16", re.S)


def raise_keys(code):
    found = list(ROOM.finditer(code))
    if len(found) != 1:
        raise SystemExit(f"the room under the keyboard was found {len(found)} times")
    struct.pack_into("<i", code, found[0].start(1), buttons.HEIGHT)


if __name__ == "__main__":
    buttons.main(*sys.argv[1:], change=raise_keys)
