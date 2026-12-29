"""Small changes in place to libraries of the stock system.

Cameras: the image's service for USB cameras tells apps that every camera is at the back and that its sensor stands upright. Those of a phone do not: apps
expect the sensor turned by 90 degrees, as in any phone, and one of the two cameras at the front. This sets both properties in the library.
Its other library turns a photo as the phone was held only if both sides are multiples of 16, as 1080 is not; it is told to leave out the few lines too many.

The script engine: when an app's main thread is busy for some seconds, OpenHarmony writes down where it stands. For each frame it may then ask the
second engine, that of ArkTS's static kind, which is found but has not begun in most programs, and the app ends by signal 11. It goes the way that
is meant for a system without that engine.

Widgets: the service for them makes its list of the apps that have widgets once, as soon as it can ask for the apps. At Harbor's very first start only a few of them
are installed by then, and the widgets of the others stayed unknown until the next start. It looks again now when all are installed and when a user starts.

Updates: OpenHarmony refuses a new version of an app if another key signed it, also for apps of the system itself. The image's apps are signed by many keys and
those that Harbor changed by one, so an update of Harbor kept their old descriptions beside the new files. Apps that come with the system's own update are now
taken; for every other app the check stays.
libraries.py LIBRARY OUT"""
import os
import struct
import sys

CHANGES = {"libusb_camera_device_manager.z.so": {
    # AddDefaultCameraPosition: from the length of the list of cameras so far, the first is at the back (1) and the second at the front (0). The room for it
    # comes from the check of the return address, which is left out.
    0x1685c: ((0x9000008f, 0xf94759ef, 0xca1d01ef, 0xca1e01ef),
              (0xa945240f,                                  # ldp x15, x9, [x0, #0x50]: where the list begins and ends
               0xcb0f012f,                                  # sub x15, x9, x15
               0xf101e1ff,                                  # cmp x15, #120: a camera has three entries of 40 bytes
               0xd503201f)),                                # nop
    0x168a8: ((0x52800034,), (0x1a9f17f4,)),                # cset w20, eq
    0x1693c: ((0xb400004f,), (0x14000002,)),                # b, over the check
    # AddDefaultSensorOrientation: 90 instead of 0, by a way round through the room of the same check.
    0x16e4c: ((0xb800441f,), (0x1400001c,)),                # b to the mov below
    0x16eb8: ((0x90000089, 0xf9475929, 0xca1d0129, 0xca1e0129),
              (0xd65f03c0,                                  # ret
               0x52800b48,                                  # mov w8, #90
               0xb8004408,                                  # str w8, [x0], #4
               0x17ffffe3)),                               # b back
}, "libusb_camera_pipeline_core.z.so": {
    # RotJpegImg: "perfect" and "trim" of jpeg_transform_info, 1 and 0, become 0 and not 0.
    0x27f34: ((0xfd408d00,), (0x2f07e600,)),                # movi d0, #0xffffffff00000000
}, "libark_jsruntime.so": {
    # ark_parse_js_frame_info_local: cbz x8 becomes b, to the same place.
    0x4bddc0: ((0xb4000168,), (0x1400000b,)),
}, "libfms.z.so": {
    # FormInfoMgr::ReloadFormInfos: cbz x0 (not loaded for this user yet) becomes b, to the same place. What is in the list already stays.
    0x146934: ((0xb40001e0,), (0x1400000f,)),
}, "libbms.z.so": {
    # BaseBundleInstaller::ProcessBundleUpdateStatus: the answer of CheckAppIdentifier, or otaInstall_. The room is that of a debug line.
    0x37e104: ((0x36000839, 0x52822422, 0x12000368, 0x90ffe6c3),
               (0x39402288,                                 # ldrb w8, [x20, #8]: otaInstall_
                0x2a190108,                                 # orr w8, w8, w25
                0x360007e8,                                 # tbz w8, #0, to the refusal
                0x1400000e)),                               # b, behind the debug line
}}


def main(library, out):
    data = bytearray(open(library, "rb").read())
    head = struct.unpack_from("<Q", data, 32)[0]
    size, count = struct.unpack_from("<HH", data, 54)
    parts = [struct.unpack_from("<IIQQQQ", data, head + i * size) for i in range(count)]
    for at, (old, new) in CHANGES[os.path.basename(library)].items():
        place = next(at - p[3] + p[2] for p in parts if p[0] == 1 and p[3] <= at < p[3] + p[5])
        if struct.unpack_from(f"<{len(old)}I", data, place) != old:
            raise SystemExit(f"{library}: not the library this was made for, at {at:x}")
        struct.pack_into(f"<{len(new)}I", data, place, *new)
    with open(out, "wb") as f:
        f.write(data)


if __name__ == "__main__":
    main(*sys.argv[1:])
