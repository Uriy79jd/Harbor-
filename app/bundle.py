"""Puts what convert/pack.py made into the app: bundle.py PACKS HARBOR.app"""
import glob
import os
import plistlib
import shutil
import sys

packs, app = sys.argv[1:]
shutil.rmtree(f"{app}/system", ignore_errors=True)
os.makedirs(f"{app}/system")
for part in ("index", "data.bin", "files"):
    shutil.move(f"{packs}/{part}", f"{app}/system/{part}")
for path in glob.glob(f"{packs}/pack*.dylib"):
    name = os.path.basename(path)[:-6]
    folder = f"{app}/Frameworks/{name}.framework"
    os.makedirs(folder)
    shutil.move(path, f"{folder}/{name}")
    os.chmod(f"{folder}/{name}", 0o755)
    with open(f"{folder}/Info.plist", "wb") as f:
        plistlib.dump(dict(CFBundleExecutable=name, CFBundleIdentifier=f"app.harbor.fresh.{name}", CFBundleName=name, CFBundlePackageType="FMWK",
                           CFBundleVersion="1", CFBundleShortVersionString="1.0", MinimumOSVersion="16.0", CFBundleSupportedPlatforms=["iPhoneOS"]), f)
