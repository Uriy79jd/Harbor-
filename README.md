# Harbor

An experiment: run OpenHarmony, the open-source base of HarmonyOS, natively inside an ordinary iPhone app. No emulator, no JIT, no
jailbreak.

**Now:** OpenHarmony 7.0's own `init` boots inside the app, reads the boot scripts and launches the system services, which find each other
through OpenHarmony's service manager and call each other (binder). One of the programs it starts is Harbor OS's home program (`home/`,
C++): the boot animation, the home screen, Settings, the System log, recent apps, the control panel and three-button navigation. It draws
through OpenHarmony's own EGL and OpenGL ES libraries. Below those, `guest/driver/` is a graphics driver that hands each call to the
iPhone's graphics processor.

The iPhone's side (`app/`) shows none of its own interface: it is one empty view for OpenHarmony's screen, which passes touches in as
Linux input events (`/dev/input/event0`) and the phone's facts and switches as files (`/sys/class/harbor`).

OpenHarmony's own window system (render_service, ArkUI) does not run yet, so there are no OpenHarmony apps (.hap). `overlay/` holds the few
files that are ours, such as the device's name.

## How it works

1. The programs and libraries come from an OpenHarmony 7.0 system image (branch `openharmony-files`, with their licences). `guest/*.c`
   are small test programs of our own, built with the OpenHarmony SDK.
2. `tools/elf2dylib.py` rewraps each program as a library iOS will load. The machine code is kept; only system calls and uses of the
   thread register are redirected.
3. `runtime/` is a stand-in for the HarmonyOS kernel. iOS gives an app one process, so every HarmonyOS program is a set of threads in
   it, with its own copy of its data beside a second view of its signed code.
4. `home/light.inc` is the light: a sun over water, and thick glass that bends what is behind it. `tools/light_preview.py` draws it in Chrome.

## Building

Every push builds `Harbor.ipa` (unsigned, for sideloading) on GitHub Actions. Before that, the same programs are run natively on an
Apple Silicon Mac and in the iPhone simulator.

## Not there yet

Most services' own libraries, name lookup, full-screen terminal programs, GPU graphics, and
HarmonyOS's own services. A system call that is missing is named in the report.

## Next

1. The services that need the graphics libraries, and drawing (render_service).
2. One OpenHarmony app on screen, opened from the home screen.

HarmonyOS is Huawei's trademark. This project is not affiliated with Huawei, and contains no files from Huawei's HarmonyOS. The app
includes files from OpenHarmony as built by the Eclipse Oniro project; see `hos/LICENSE` and `hos/NOTICE.txt` in the app.
