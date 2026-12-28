"""The image's list of system apps with special rights names the signer of each. For a few it names another than the one that signed the app in
the same image, and OpenHarmony then does not install that app. For those needed here this adds the image's own signer.
signers.py SYSTEM LIST: write the image's list to LIST that way. SYSTEM is what get_system.sh made."""
import base64
import glob
import hashlib
import json
import re
import sys

NEEDED = {      # bundle: its folder in system/app
    "com.ohos.floatingnavigation": "com.ohos.floatingnavigation",       # the three buttons for back, home and recent apps
    "com.ohos.calendardata": "com.ohos.calendardata",                   # where calendar apps keep their events
    "com.ohos.contacts": "com.ohos.contacts",
    "com.ohos.settings": "com.ohos.settings",                           # Harbor signs it anew (apps/settings/stock.py)
    "com.ohos.filemanager": "com.ohos.filemanager",
    "com.ohos.ringtonelibrary.ringtonelibrarydata": "com.ohos.ringtonelibrary.RingtoneLibraryData",     # the system's sounds
    "com.ohos.backgroundtaskmgr.resources": "com.ohos.backgroundtaskmgr.resources",                     # texts for apps that go on in the background
    "com.hmos.mediacontroller": "com.hmos.mediacontroller",             # what plays, with its buttons
}


def signer(app):
    data = open(app, "rb").read()
    info = re.search(rb'"bundle-info".{0,3000}?"bundle-name":"([^"]+)"', data, re.S)
    cert = info and re.search(rb"-----BEGIN CERTIFICATE-----(.*?)-----END CERTIFICATE-----", info[0], re.S)
    if not cert:
        raise SystemExit(f"{app}: its signer cannot be read")
    return hashlib.sha256(base64.b64decode(re.sub(rb"\\[nr]|\s", b"", cert[1]))).hexdigest().upper()


def main(system, out):
    rights = json.load(open(f"{system}/system/etc/app/install_list_capability.json"))
    listed = {e["bundleName"]: e for e in rights["install_list"]}
    for name, folder in NEEDED.items():
        apps = glob.glob(f"{system}/system/app/{folder}/*.hap")
        if not apps or name not in listed:
            raise SystemExit(f"{name} is not in this system")
        for app in apps:
            if signer(app) not in listed[name]["app_signature"]:
                listed[name]["app_signature"].append(signer(app))
    with open(out, "w") as f:
        json.dump(rights, f, indent=4)


if __name__ == "__main__":
    main(*sys.argv[1:])
