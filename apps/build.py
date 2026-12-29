#!/usr/bin/env python3
"""Harbor's own OpenHarmony apps: build.py OUT [APP...]    makes OUT/APP.hap, compiled, packed and signed; without APP all of apps/list

An app is a folder here:
    app.json        what a module.json has, "app" and "module" together; what all apps share is added below. Three parts are ours:
                    "ids": "0x02000000", where its resource numbers begin, for an app that is one of two modules of the same bundle;
                    "sign": { "apl": "normal", "feature": "hos_normal_app", "acls": [] } for apps that need more rights, and
                    "granted": [...], the permissions that need no question at first use, as the stock system has it for its own camera; nothing else
    ets/            its ArkTS. The folder common/ here is laid in as ets/common/, so a page imports '../common/Glass'
    resources/      base/, dark/ and so on, as in any project
    native/         only where ArkTS is not enough: native/build.sh OUT puts its libraries into OUT/arm64-v8a/

HARBOR_SDK names the folder of the SDK of OpenHarmony 7.0 (API 26); the first time it is fetched (get_sdk). Needs Linux on x86-64, node and java.
sign(HAP, OUT, BUNDLE, ...) can be used for a ready package too."""
import json
import os
import re
import shutil
import subprocess
import sys
import time
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
SDK = os.path.abspath(os.environ.get("HARBOR_SDK", os.path.expanduser("~/.cache/harbor-sdk")))
FROM = "https://github.com/openharmony-rs/ohos-sdk/releases/download/v7.0/ohos-sdk-windows_linux-public.tar.gz"
SUM = "130a438c"
API = 26
APP = {"minAPIVersion": API, "targetAPIVersion": API, "apiReleaseType": "Release", "compileSdkVersion": "26.0.0.38", "compileSdkType": "OpenHarmony",
       "bundleType": "app", "debug": False, "buildMode": "release", "vendor": "harbor", "distributedNotificationEnabled": True}
MODULE = {"deviceTypes": ["default", "tablet", "phone"], "deliveryWithInstall": True, "installationFree": False, "virtualMachine": "ark24.0.0.0",
          "compileMode": "esmodule", "metadata": [{"name": "ArkTSPartialUpdate", "value": "true"}, {"name": "partialUpdateStrictCheck", "value": "all"}],
          "dependencies": []}


def run(*args, **more):
    p = subprocess.run([str(a) for a in args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, **more)
    if p.returncode:
        raise SystemExit(f"{p.stdout}\n{' '.join(str(a) for a in args[:4])} ... ended with {p.returncode}")
    return p.stdout


def get_sdk():
    if os.path.isdir(f"{SDK}/ets") and os.path.isdir(f"{SDK}/toolchains"):
        return
    os.makedirs(SDK, exist_ok=True)
    run("bash", "-euo", "pipefail", "-c", f"""cd "$1"; mkdir -p dl; for p in aa ab; do curl -fsSL --retry 3 -o dl/$p {FROM}.$p & done; wait
        cat dl/aa dl/ab | sha256sum | grep -q '^{SUM}' || {{ echo 'The SDK did not arrive whole'; exit 1; }}
        cat dl/aa dl/ab | tar xz -C dl --wildcards '*linux/ets-*' '*linux/js-*' '*linux/toolchains-*'
        for z in $(find dl -name '*.zip'); do unzip -qo $z; done; rm -rf dl""", "-", SDK)


def know_components():
    """The compiler has two lists of ArkUI's components, and the one for modules (tsconfig.esm.json) was left behind: no SymbolGlyph, no words in
    a ForEach. It gets the other one's."""
    loader = f"{SDK}/ets/build-tools/ets-loader"
    full, modules = (json.loads(re.sub(r",(\s*[\]}])", r"\1", open(f"{loader}/{n}.json").read())) for n in ("tsconfig", "tsconfig.esm"))
    if modules["compilerOptions"].get("ets") != full["compilerOptions"]["ets"]:
        modules["compilerOptions"]["ets"] = full["compilerOptions"]["ets"]
        with open(f"{loader}/tsconfig.esm.json", "w") as f:
            json.dump(modules, f, indent=2)
    # It also reads only @Component structs from other files. This has it read @ComponentV2 ones too, with its own function for them.
    path, start = f"{loader}/lib/process_import.js", "const m={hasRecycle:!1};if(_typescript.default.isStructDeclaration(e)"
    code = open(path).read()
    if "/*V2*/" not in code:
        if code.count(start) != 1:
            raise SystemExit(f"{path} is not the one of the 7.0 SDK")
        more = "/*V2*/if(_typescript.default.isStructDeclaration(e)&&isComponentV2(e)){const v=e.name.getText();parseComponentInImportNode(e,_.has(v)?_.get(v):n.has(v)?n.get(v):v,void 0,{hasRecycle:!1},void 0)}"
        with open(path, "w") as f:
            f.write(code.replace(start, more + start))
    # And it knows how a module @ohos.x is asked for, but not one of the few @arkts.x, such as Decimal.
    path, start = f"{loader}/lib/validate_ui_syntax.js", "function processSystemApi(e,a=!1,c=null,l=!1){"
    code = open(path).read()
    if "/*arkts*/" not in code:
        if code.count(start) != 1:
            raise SystemExit(f"{path} is not the one of the 7.0 SDK")
        more = """/*arkts*/a&&(e=e.replace(/import\\s+(\\w+)\\s+from\\s+['"]@arkts\\.([^'"]+)['"]/g,"import $1 from '@ohos.arkts.$2'"));"""
        with open(path, "w") as f:
            f.write(code.replace(start, start + more))


def sign(hap, out, bundle, apl="normal", feature="hos_normal_app", acls=(), restricted=()):
    """Sign with OpenHarmony's public release key, which the stock system trusts."""
    lib = f"{SDK}/toolchains/lib"
    profile = json.load(open(f"{lib}/UnsgnedReleasedProfileTemplate.json"))
    now = int(time.time())
    profile["validity"] = {"not-before": now - 5 * 365 * 86400, "not-after": now + 20 * 365 * 86400}
    profile["bundle-info"].update({"bundle-name": bundle, "apl": apl, "app-feature": feature})
    profile["acls"] = {"allowed-acls": list(acls) or [""]}
    profile["permissions"] = {"restricted-permissions": list(restricted)}
    plain, p7b = out + ".json", out + ".p7b"
    with open(plain, "w") as f:
        json.dump(profile, f)
    key = ["-keystoreFile", f"{lib}/OpenHarmony.p12", "-keystorePwd", "123456", "-keyPwd", "123456", "-signAlg", "SHA256withECDSA", "-mode", "localSign"]
    tool = ["java", "-jar", f"{lib}/hap-sign-tool.jar"]
    run(*tool, "sign-profile", *key, "-keyAlias", "openharmony application profile release", "-profileCertFile", f"{lib}/OpenHarmonyProfileRelease.pem",
        "-inFile", plain, "-outFile", p7b)
    chain = out + ".cer"
    certificates(chain, profile["bundle-info"]["distribution-certificate"])
    run(*tool, "sign-app", *key, "-keyAlias", "openharmony application release", "-appCertFile", chain, "-profileFile", p7b,
        "-inFile", hap, "-outFile", out, "-compatibleVersion", API, "-signCode", "1")
    for f in (plain, p7b, chain):
        os.remove(f)


def certificates(path, own):
    """The chain of the release key: its own certificate, then the two above it from the key store."""
    text = own
    for name in ("openharmony application ca", "openharmony application root ca"):
        out = subprocess.run(["keytool", "-exportcert", "-rfc", "-keystore", f"{SDK}/toolchains/lib/OpenHarmony.p12", "-storepass", "123456", "-alias", name],
                             stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, check=True).stdout
        text += re.search(r"-----BEGIN.*?END CERTIFICATE-----\n?", out, re.S)[0]
    with open(path, "w") as f:
        f.write(text.replace("\r", ""))


def name_modules(folder):
    """The compiler, called as here, leaves "import { x } from '@kit.Y'" as it is, and no phone has such a module: the app ends as it starts. So each
    name is taken from the module that has it, by the SDK's own list."""
    def spelled(m):
        with open(f"{SDK}/ets/build-tools/ets-loader/kit_configs/{m[2]}.json") as f:
            has = json.load(f)["symbols"]
        lines = []
        for word in filter(None, (w.strip() for w in m[1].split(","))):
            word = re.sub(r"^type\s+", "", word)
            name, _, own = (w.strip() for w in word.partition(" as "))
            where = re.sub(r"\.d\.e?ts$", "", has[name]["source"])
            bound = has[name]["bindings"]
            lines.append(f"import {own or name} from '{where}';" if bound == "default" else f"import {{ {bound if bound == (own or name) else f'{bound} as {own or name}'} }} from '{where}';")
        return " ".join(lines) + "\n" * m[0].count("\n")
    for at, _, files in os.walk(folder):
        for file in files:
            if file.endswith((".ets", ".ts")):
                with open(f"{at}/{file}") as f:
                    text = f.read()
                new = re.sub(r"import\s*\{([^}]*)\}\s*from\s*['\"](@kit\.\w+)['\"];?", spelled, text)
                if "@kit." in re.sub(r"//.*|/\*.*?\*/", "", new, flags=re.S):
                    raise SystemExit(f"{at}/{file}: a kit is imported in another way than import {{ ... }}")
                if new != text:
                    with open(f"{at}/{file}", "w") as f:
                        f.write(new)


def build(name, out):
    work = f"{out}/{name}.build"
    shutil.rmtree(work, ignore_errors=True)
    shutil.copytree(f"{HERE}/{name}", f"{work}/src")
    if os.path.isdir(f"{HERE}/common"):
        shutil.copytree(f"{HERE}/common", f"{work}/src/ets/common", dirs_exist_ok=True)
    name_modules(f"{work}/src/ets")
    about = json.load(open(f"{work}/src/app.json"))
    signing = about.pop("sign", {})
    about.pop("granted", None)
    first = about.pop("ids", "0x01000000")       # two modules of one bundle share a process: with the same numbers one gets the other's colours
    about["app"] = {**APP, **about["app"]}
    about["module"] = {**MODULE, "packageName": about["module"]["name"], **about["module"]}
    bundle, module = about["app"]["bundleName"], about["module"]["name"]
    with open(f"{work}/module.json", "w") as f:
        json.dump(about, f)
    # resources: gives every $string:x in module.json its number, and the numbers to the compiler
    os.makedirs(f"{work}/res")
    run(f"{SDK}/toolchains/restool", "-i", f"{work}/src", "-j", f"{work}/module.json", "-p", bundle, "-m", module, "-o", f"{work}/res",
        "-r", f"{work}/ResourceTable.txt", "-f", "-e", first)
    # ArkTS
    loader = f"{SDK}/ets/build-tools/ets-loader"
    config = {"projectRootPath": f"{work}/src", "modulePathMap": {module: f"{work}/src"}, "moduleName": module}
    with open(f"{work}/build.json", "w") as f:
        json.dump(config, f)
    env = {**os.environ, "aceModuleRoot": f"{work}/src/ets", "aceModuleJsonPath": f"{work}/res/module.json",
           "aceProfilePath": f"{work}/src/resources/base/profile", "aceBuildJson": f"{work}/build.json", "appResource": f"{work}/ResourceTable.txt",
           "compileMode": "esmodule", "compilerType": "ark", "minPlatformVersion": str(API)}

    def compile(config, to):
        """Makes TO/modules.abc"""
        os.makedirs(f"{to}.cache")
        log = run("node", f"{loader}/node_modules/webpack/bin/webpack.js", "--config", config, "--env", "buildMode=release", "compilerType=ark", "sourceMap=none",
                  cwd=loader, env={**env, "aceModuleBuild": to, "cachePath": f"{to}.cache"})
        if "ERROR" in log or not os.path.isfile(f"{to}/modules.abc"):
            raise SystemExit(log)
        return log

    print("\n".join(line for line in compile("webpack.config.js", f"{work}/ets").splitlines() if "WARN" in line))
    if any(m.get("name") == "ohos.extension.form" for e in about["module"].get("extensionAbilities", []) for m in e.get("metadata", [])):
        compile(f"{HERE}/cards.config.js", f"{work}/cards")
        shutil.copyfile(f"{work}/cards/modules.abc", f"{work}/ets/widgets.abc")
    # one package
    pack = {"summary": {"app": {"bundleName": bundle, "bundleType": "app", "version": {"code": about["app"]["versionCode"], "name": about["app"]["versionName"]}},
                        "modules": [{"mainAbility": about["module"].get("mainElement", ""), "deviceType": about["module"]["deviceTypes"],
                                     "abilities": [{"name": a["name"], "label": a.get("label", "")} for a in about["module"].get("abilities", [])],
                                     "extensionAbilities": [{"name": a["name"], "forms": []} for a in about["module"].get("extensionAbilities", [])],
                                     "distro": {"moduleType": about["module"]["type"], "installationFree": False, "deliveryWithInstall": True, "moduleName": module},
                                     "apiVersion": {"compatible": API, "releaseType": "Release", "target": API}}]},
            "packages": [{"deviceType": about["module"]["deviceTypes"], "moduleType": about["module"]["type"], "deliveryWithInstall": True, "name": f"{module}-default"}]}
    with open(f"{work}/pack.info", "w") as f:
        json.dump(pack, f)
    libraries = []
    if os.path.isfile(f"{HERE}/{name}/native/build.sh"):
        run("bash", f"{HERE}/{name}/native/build.sh", f"{work}/libs")
        libraries = ["--lib-path", f"{work}/libs"]
    plain = f"{work}/{name}.hap"
    run("java", "-jar", f"{SDK}/toolchains/lib/app_packing_tool.jar", "--mode", "hap", "--force", "true", "--json-path", f"{work}/res/module.json",
        "--ets-path", f"{work}/ets", "--resources-path", f"{work}/res/resources", "--index-path", f"{work}/res/resources.index",
        "--pack-info-path", f"{work}/pack.info", *libraries, "--out-path", plain)
    sign(plain, f"{out}/{name}.hap", bundle, **signing)
    with zipfile.ZipFile(f"{out}/{name}.hap") as z:
        print(f"{name}.hap: {bundle}, {sum(i.file_size for i in z.infolist()) >> 10} KB, {len(z.namelist())} files")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    get_sdk()
    know_components()
    os.makedirs(sys.argv[1], exist_ok=True)
    with open(f"{HERE}/list") as f:
        listed = [line.split()[0] for line in f if line.strip() and not line.startswith("#")]
    for each in sys.argv[2:] or listed:
        build(each.strip("/").split("/")[-1], os.path.abspath(sys.argv[1]))
