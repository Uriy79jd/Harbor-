"""OpenHarmony's bar with the three buttons lies at the very bottom of the screen, where an iPhone shows its own home bar. This makes the bar
70 high instead of 30: a dock of 48 with the buttons (ui/buttons), and under it the room of the iPhone's.
buttons.py APP CHANGED: APP is Floatingnavigation.hap."""
import re
import struct
import sys
import zipfile
import zlib

CODE = "ets/modules.abc"
# width, height, percentage ... of the bar, one after the other: load a number, keep it as the module's variable
BAR = re.compile(rb"\x62\xa0\x0a\x00\x00\x7c.\x62(\x1e\x00\x00\x00)\x7c.\x62\xc8\x00\x00\x00\x7c.\x62\x10\x00\x00\x00\x7c.", re.S)
HEIGHT = 70


def raise_bar(code):
    found = list(BAR.finditer(code))
    if len(found) != 1:
        raise SystemExit(f"the height of the bar was found {len(found)} times")
    struct.pack_into("<i", code, found[0].start(1), HEIGHT)


def main(app, out, change=raise_bar):
    """Writes the app with its program code changed in place."""
    data = bytearray(open(app, "rb").read())
    with zipfile.ZipFile(app) as z:
        entry, start = z.getinfo(CODE), z.start_dir
    if entry.compress_type:
        raise SystemExit(f"{app}: {CODE} is compressed")
    n, extra = struct.unpack_from("<HH", data, entry.header_offset + 26)
    at = entry.header_offset + 30 + n + extra
    code = data[at:at + entry.file_size]
    summed = struct.unpack_from("<I", code, 8)[0] == zlib.adler32(code[12:])
    change(code)
    if len(code) != entry.file_size:
        raise SystemExit("the code must keep its size")
    if summed:
        struct.pack_into("<I", code, 8, zlib.adler32(code[12:]))
    data[at:at + entry.file_size] = code
    crc, name = struct.pack("<I", zlib.crc32(code)), CODE.encode()
    if not entry.flag_bits & 8:
        data[entry.header_offset + 14:entry.header_offset + 18] = crc
    while data[start:start + 4] == b"PK\1\2":
        n, extra, comment = struct.unpack_from("<HHH", data, start + 28)
        if data[start + 46:start + 46 + n] == name:
            data[start + 16:start + 20] = crc
        start += 46 + n + extra + comment
    with open(out, "wb") as f:
        f.write(data)


if __name__ == "__main__":
    main(*sys.argv[1:])
