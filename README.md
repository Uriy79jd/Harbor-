# Harbor

An experiment: run OpenHarmony, the open-source base of HarmonyOS, natively inside an ordinary iPhone app. No emulator, no JIT, no
jailbreak.

**Now:** OpenHarmony 7.0's own `init` boots inside the app: it reads the boot scripts and launches the system services, which find each
other through OpenHarmony's service manager and call each other (binder). Over it stands Harbor's own interface: a home screen, Settings,
a control panel, recent apps and three-button navigation. The Terminal app is the real shell and command-line tools of OpenHarmony 7.0 on
the phone's own processor. The System log shows what the system says while it runs, and Tests makes a report to copy.

The interface is drawn by this app (`app/Sources`), not by OpenHarmony: its drawing service (render_service) starts, but still waits for
a graphics driver, so there are no OpenHarmony apps (.hap) on screen yet. `overlay/` holds the few settings that are ours, such as the
device's name.

## How it works

1. The programs and libraries come from an OpenHarmony 7.0 system image (branch `openharmony-files`, with their licences). `guest/*.c`
   are small test programs of our own, built with the OpenHarmony SDK.
2. `tools/elf2dylib.py` rewraps each program as a library iOS will load. The machine code is kept; only system calls and uses of the
   thread register are redirected.
3. `runtime/` is a stand-in for the HarmonyOS kernel. iOS gives an app one process, so every HarmonyOS program is a set of threads in
   it, with its own copy of its data beside a second view of its signed code.
4. `app/` is the iPhone app. One shader (`LightShader.swift`) draws a sun over water and every pane of glass lit by that sun; one clock
   (`Shell.swift`) moves everything on springs, so that any animation can be interrupted. `tools/light_preview.py` draws the same light
   in Chrome, and pushing to the `look` branch takes pictures of the interface.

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
