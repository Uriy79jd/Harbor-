#!/usr/bin/env python3
"""A system app that Harbor changed no longer fits its signature, and OpenHarmony does not install it then. This signs it again with OpenHarmony's
public release key (part of its SDK, trusted by the stock system), and it keeps the name and the rights that its old signature gave it.
sign.py APP...      each is replaced by its signed self

HARBOR_SDK is the folder of the SDK of OpenHarmony 7.0 (API 26); the first time it is fetched. Needs java."""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

SDK = os.path.abspath(os.environ.get("HARBOR_SDK", os.path.expanduser("~/.cache/harbor-sdk")))
FROM = "https://github.com/openharmony-rs/ohos-sdk/releases/download/v7.0/ohos-sdk-windows_linux-public.tar.gz"
SUM = "130a438cbcddd46a2a5b09ee9925339cddf4cca99223329b860f96a5c72f338f"
LIB = f"{SDK}/toolchains/lib"
KEY = ["-keystoreFile", f"{LIB}/OpenHarmony.p12", "-keystorePwd", "123456", "-keyPwd", "123456", "-signAlg", "SHA256withECDSA"]
PEM = r"-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----"


def run(*args):
    p = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if p.returncode:
        raise SystemExit(f"{p.stdout}\n{' '.join(args[:4])} ... ended with {p.returncode}")
    return p.stdout


def get_sdk():
    if os.path.isdir(f"{SDK}/ets") and os.path.isdir(LIB):
        return
    os.makedirs(SDK, exist_ok=True)
    run("bash", "-euo", "pipefail", "-c", f"""cd "$1"; mkdir -p dl; for p in aa ab; do curl -fsSL --retry 3 -o dl/$p {FROM}.$p & done; wait
        cat dl/aa dl/ab | sha256sum | grep -q '^{SUM} ' || {{ echo 'The SDK did not arrive whole'; exit 1; }}
        cat dl/aa dl/ab | tar xz -C dl --wildcards '*linux/ets-*' '*linux/js-*' '*linux/toolchains-*'
        for z in $(find dl -name '*.zip'); do unzip -qo $z; done; rm -rf dl""", "-", SDK)


def tool(command, *args):
    return run("java", "-jar", f"{LIB}/hap-sign-tool.jar", command, *args)


def rights(app):
    """What the old signature says about the app."""
    data = open(app, "rb").read()
    at = end = data.rfind(b'"bundle-info"')
    while 0 < at and end - at < 5000:       # it begins some way before this
        at = data.rfind(b"{", 0, at)
        try:
            found = json.JSONDecoder().raw_decode(data[at:at + 200000].decode("utf-8", "replace"))[0]
        except ValueError:
            continue
        if "bundle-info" in found:
            return found
    raise SystemExit(f"{app}: its old signature cannot be read")


def sign(app):
    get_sdk()
    with open(f"{LIB}/UnsgnedReleasedProfileTemplate.json") as f:
        own = json.load(f)["bundle-info"]["distribution-certificate"]
    profile = rights(app)
    profile["bundle-info"].pop("development-certificate", None)
    profile["bundle-info"]["distribution-certificate"] = own
    profile["type"] = "release"
    profile["validity"] = {"not-before": 1594865258, "not-after": 4102444800}
    with tempfile.TemporaryDirectory() as t:
        with open(f"{t}/profile.json", "w") as f:
            json.dump(profile, f)
        tool("sign-profile", *KEY, "-mode", "localSign", "-keyAlias", "openharmony application profile release",
             "-profileCertFile", f"{LIB}/OpenHarmonyProfileRelease.pem", "-inFile", f"{t}/profile.json", "-outFile", f"{t}/profile.p7b")
        above = []                      # the two certificates over the key's own one
        for name in ("openharmony application ca", "openharmony application root ca"):
            text = run("keytool", "-exportcert", "-rfc", "-alias", name, "-keystore", f"{LIB}/OpenHarmony.p12", "-storepass", "123456")
            above.append(re.search(PEM, text, re.S)[0])
        with open(f"{t}/chain.cer", "w") as f:
            f.write("\n".join([own.strip(), *above]) + "\n")
        tool("sign-app", *KEY, "-mode", "localSign", "-keyAlias", "openharmony application release", "-appCertFile", f"{t}/chain.cer",
             "-profileFile", f"{t}/profile.p7b", "-inFile", app, "-outFile", f"{t}/signed.hap", "-compatibleVersion", "26", "-signCode", "1")
        tool("verify-app", "-inFile", f"{t}/signed.hap", "-outCertChain", f"{t}/c.cer", "-outProfile", f"{t}/p.p7b")
        shutil.copyfile(f"{t}/signed.hap", app)


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    for one in sys.argv[1:]:
        sign(one)
