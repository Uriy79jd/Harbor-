# Harbor

An experiment: run HarmonyOS programs natively inside an ordinary iPhone app. No emulator, no JIT, no jailbreak.

**Now:** a set of real HarmonyOS command-line programs, built with the OpenHarmony 7.0 SDK, run on the phone's own processor. They start
other programs, use threads, survive crashes, use the network and draw on a screen. The app runs them as tasks and makes a report to copy.

It is not HarmonyOS itself: there is no home screen, no HarmonyOS apps (.hap) and no AppGallery yet.

## How it works

1. `guest/*.c` are compiled with the OpenHarmony SDK into normal HarmonyOS arm64 programs.
2. `tools/elf2dylib.py` rewraps each program as a library iOS will load. The machine code is kept; only system calls and uses of the
   thread register are redirected.
3. `runtime/` is a stand-in for the HarmonyOS kernel. iOS gives an app one process, so every HarmonyOS program is a set of threads in
   it, with its own copy of its data beside a second view of its signed code.
4. `app/` is the iPhone app.

## Building

Every push builds `Harbor.ipa` (unsigned, for sideloading) on GitHub Actions. Before that, the same programs are run natively on an
Apple Silicon Mac and in the iPhone simulator.

## Not there yet

Dynamically linked programs, fork() without exec, signal handlers, epoll, shared memory, name lookup, GPU graphics, and HarmonyOS's own
services. A system call that is missing is named in the report.

## Next

1. Load HarmonyOS's shared libraries (its dynamic linker), so unmodified programs run.
2. HarmonyOS's message passing between programs, which its services need.
3. One HarmonyOS app on screen.
4. The home screen.

HarmonyOS is Huawei's trademark. This project is not affiliated with Huawei. It contains no HarmonyOS
system files; the test programs are linked with OpenHarmony's open-source C library.
