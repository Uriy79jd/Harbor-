"""The image's list of system apps with special rights names the signer of each. For a few it names another than the one that signed the app in
the same image, and OpenHarmony then does not install that app. For those needed here this adds the image's own signer.
signers.py SYSTEM LIST: write the image's list to LIST that way. SYSTEM is what get_system.sh made."""
import base64
import glob
import hashlib
import json
import re
import sys

NEEDED = ["com.ohos.floatingnavigation",               # the three buttons for back, home and recent apps
          "com.ohos.calendardata"]                     # where Calendar Kit keeps all events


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
    for name in NEEDED:
        for app in glob.glob(f"{system}/system/app/{name}/*.hap"):
            if signer(app) not in listed[name]["app_signature"]:
                listed[name]["app_signature"].append(signer(app))
    with open(out, "w") as f:
        json.dump(rights, f, indent=4)


if __name__ == "__main__":
    main(*sys.argv[1:])
