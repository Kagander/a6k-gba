# a6k-gba

A GBA emulator that runs on the Sony ILCE-6000 as a PlayMemories Camera App. Read [PLAN.md](PLAN.md) first: it has the design, the phases and what "done" means for each. Update the status line of a phase in PLAN.md when you finish it, and record new facts here.

## Related workspaces on this Mac

- `~/Documents/a6k-emulator` is the camera emulator (QEMU fork plus macOS app). Its `AGENTS.md` describes how to build it, how to install an APK, how to drive buttons and how to read the guest logs. Read it before touching the emulator. Fix emulator bugs there, in that repository, not here.
- Use clones (`cp -c`) of the user's NAND and card for every test. Never install into `~/Library/Application Support/A6K Emulator/camera.nand` without asking.

## Rules

- Commits: plain messages, no `Co-Authored-By` and no "Generated with" lines. The repository's local Git identity is already set to the user's GitHub no-reply address.
- Keep ROMs, BIOS images, saves, card images, the toolchain and built APKs out of Git (see `.gitignore`). Test only with homebrew, test suites, or files the user supplies.
- Keep console-maker logos, wordmarks and boot screens out of the app, its icon and the screenshots.
- Do not download anything large (NDK, build-tools) without telling the user what and how big it is first.
- Say what was verified and how. "Builds" is not "runs on the LCD"; "runs in the emulator" is not "runs on the camera".

## Facts collected on 2026-11-28

Verified by reading DoomCam's source and README ([EfelerGibi/A6000-DOOM](https://github.com/EfelerGibi/A6000-DOOM), GPL-2.0), the only native game known to run on this camera:

- **Toolchain.** NDK r16b (last with GCC; `APP_ABI := armeabi-v7a`, `APP_PLATFORM := android-14`, `NDK_TOOLCHAIN_VERSION := 4.9`), SDK build-tools 30.0.3, an API 28 `android.jar`, `javac -source 1.8 -target 1.8`. Build stages: `ndk-build` → `aapt package` → `javac` → `d8 --min-api 9` → `aapt add` (dex and `lib/armeabi-v7a/*.so`) → `zipalign` → `apksigner`.
- **Signing.** v1 only, with `--min-sdk-version 9` so apksigner picks SHA-1 digests. Android 2.3 cannot verify SHA-256 JAR signatures and the camera then refuses the app without a useful message.
- **Manifest.** `minSdkVersion 9`, `targetSdkVersion 10`, landscape, `Theme.NoTitleBar.Fullscreen`, `WRITE_EXTERNAL_STORAGE`, a `MAIN`/`LAUNCHER` activity.
- **Display.** The surface is 640x480 RGB_565. Drawing an ARGB_8888 bitmap into it cost 99 ms per frame (conversion and dithering). The fast path is `holder.setFormat(PixelFormat.RGB_565)`, an RGB_565 bitmap, a `Paint` with dither, filter and anti-alias off, and a 1:1 `drawBitmap`; scaling is done in C. `lockCanvas` then waits about 17 ms on the display, so the panel gives roughly 30 frames per second. SurfaceView rotates 2–3 buffers: clear about 8 frames after a surface change.
- **Keys** arrive as scan codes (`KeyEvent.getScanCode()`): up 103, down 108, left 105, right 106, centre 232, shutter half 516/517, shutter full 518, MENU 514 (also 229), trash 595 (also 513), Fn 520, AEL 532, C1 622, Playback 207, MOVIE 515, rear wheel 528 clockwise / 529 counter-clockwise (522/523 on other bodies), top dial 525 / 526. Dials send a key-down per click and need a timed release.
- **Key ownership.** Override `dispatchKeyEvent` and call the handlers directly instead of `super`; otherwise the camera UI takes keys. The centre button still also reaches the camera UI, so do not map anything essential to it.
- **Camera services.** Broadcast `com.android.server.DAConnectionManagerService.AppInfoReceive` (`package_name`, `class_name`) on every resume, and `com.android.server.DAConnectionManagerService.apo` with `apo_info = "APO/NO"` to stop auto power off.
- **Storage.** The app's private `/data` area is a few hundred KB. Everything large is read from and written to the card (`Environment.getExternalStorageDirectory()`, with fallbacks such as `/sdcard`, `/mnt/sdcard`).
- **Logging.** There is no adb on a stock camera. Write a log file to the card. In the emulator the Android log ring is readable (Logcat tab; `Log.i` with one tag).
- **Sound: none for apps.** The camera's AudioFlinger uses the stub hardware (`Using stubbed audio hardware. No sound will be produced.` in the boot log): its only real output is `/dev/eac`, Google's emulator device. `AudioTrack` opens and accepts samples, and they are thrown away. Confirmed on a real α6000 (silent) and in the emulator's log. Details in PLAN.md, Phase 6. Do not add sound through Android.

From the emulator workspace:

- The SoC model is a four-core Cortex-A5. The emulator runs DoomCam at 27–29 frames per second; a real camera is reported at about 26.
- The LCD's pixels are not square: the emulator shows the 640x480 frame at 16:9, so one pixel is 4/3 as wide as it is high.
- Install path in the emulator: Sony-PMCA-RE with the socket backend in `a6k-emulator/a6000-qemu/tools/pmca-socket/`, or the workbench's APK install (`pm install -r`; not yet tried with a real APK).
- Launching an app headless (`monkey`, `am`) does not hand the display over; apps must be started from the camera's Application menu with button presses.
- This Mac: Apple Silicon, Rosetta works, JDK 21 at `/usr/bin/java`, Homebrew `ld.lld` present. NDK r16b and build-tools 30.0.3 run under Rosetta (see below).

## Build and test

```sh
./setup.sh                                  # once: toolchain/ (about 940 MB), gpSP pinned + patches/gpsp/*.patch
./build.sh                                  # -> A6KGBA.apk (core with dynarec, frontend, app)
tools/fetch-test-roms.sh                    # once: open test ROMs into roms/ (3 MB)
host/test.sh                                # host checks, no emulator needed; --update after an intended change

python3 tools/emu.py start                  # headless engine on clones in .emu/ (about 20-35 s to the shooting screen)
python3 tools/emu.py install A6KGBA.apk     # Sony-PMCA-RE over the virtual USB cable, about 1 minute
python3 tools/emu.py launch                 # starts the app; only right after an install (see below)
python3 tools/emu.py key down shutter       # camera buttons (names in tools/emu.py); --hold MS, --gap MS
python3 tools/emu.py shot .emu/x.png        # LCD screendump
python3 tools/emu.py logcat gbacam          # new Android log lines with that tag (--all for everything)
python3 tools/emu.py stop
tools/stage-card.sh [--selftest|--no-selftest]   # games (and the self-test) onto the card clone, VM stopped
python3 tools/emu.py card-ls|card-put|card-get|card-rm ...                    # card clone, VM stopped
```

- Code layout: `jni/frontend/` is portable C (libretro host, saves, states, scaler) shared by the app and `host/gbarun.c`. `jni/android/` is the camera side: `emu_thread.c` (the only thread that calls the core: pacing, skip decisions, commands, self-test), `gbacam_jni.c` (JNI, log file, scaled blit), `probe.c`. `src/com/a6kgba/`: `GbaActivity` (state, keys, actions; a render thread runs blocking actions), `Ui` (all drawing), `Native`, `Settings`, `KeyMap`. `jni/core/gpsp` is cloned and pinned by `setup.sh` and ignored by Git; changes to it are patch files in `patches/gpsp/`, applied by `setup.sh`. Do not edit the core in place without also updating the patch (`git -C jni/core/gpsp diff > patches/gpsp/NNNN-name.patch`).
- `host/expected-hashes.txt`: `ROM FRAMES KEYS HASH [DYNAREC_HASH]`. HASH is the interpreter's (Mac and camera must agree); DYNAREC_HASH is the camera's ARM recompiler where its timing makes the frame differ. A hash change after a frontend change is a bug unless intended; look at the PPMs before `--update`.
- **On-camera self-test.** `tools/stage-card.sh --selftest` copies the expected hashes, ROMs and key scripts (renamed to 8.3) to `GBA/selftest/`. When `GBA/selftest/selftest.txt` exists the app runs it at start with both cores, shows a report and writes `GBA/selftest/result.txt`; a mismatching run also writes its last frame as `NAME.PPI` (interpreter) or `NAME.PPD` (dynarec), PPM data. Remove it with `--no-selftest`.
- `tools/emu.py` runs the app bundle's engine (`a6k-emulator/A6K Emulator.app/Contents/Resources/Engine`) with the app's own arguments plus a QMP socket and `usb-socket=127.0.0.1:7653`. By default it clones (`cp -c`) `camera-before-doom-20261128-121023.nand` and `Virtual SD 4 GB before-capture-20261127.img` from the app's data folder into `.emu/`, never the live `camera.nand` or the card the app has open. `start --fresh` re-clones (and loses the installed app). It can run while the user's app is running.
- The camera switches itself off after about a minute without input (black panel, no reaction to keys); `emu.py stop` and `start` again. Waiting on a camera menu for long runs into it.
- Starting the app: right after an install the camera is on the shooting screen and MENU opens the Playback tab; `emu.py launch` then does MENU, up, left, down, OK, OK. Anywhere else MENU opens the last used tab: screenshot and navigate by hand (Application tab → Application List → the app is the first entry). The installer needs the camera on its shooting screen: quit the app (MENU) first, or it reports "No devices found".
- **Never feed host keys as fast as possible to a game**: `emu.py key` holds 300 ms and waits 1200 ms by default; av-cam samples buttons every ~43 ms.
- **ndk-build** r16b refuses an arm64 host. `build.sh` runs it through `arch -x86_64 /bin/bash`.
- **d8 2.1.7 with JDK 21** crashes (`NullPointerException … String.length()`) on any class with a `MethodParameters` attribute, which javac 21 writes for inner, anonymous and local classes and for bridge methods of generic interfaces (a `Comparator<File>`). Use static nested or top-level classes, pass the outer object explicitly, and use raw types for such interfaces. `build.sh` stops with the class names if one slips in.
- gpSP's arm64 recompiler does not assemble on macOS (ELF-only directives), so the Mac runner is interpreter-only; recompiler checks run on the (emulated) camera.

## Drawing the UI

- `src/com/a6kgba/Ui.java` draws every screen except the game picture. The panel's pixels are 4/3 as wide as they are high, so screens are laid out in a logical 853x480 space and squeezed by 0.75 (`Ui.begin`/`Ui.end`); `emu.py shot --wide` shows the result as the panel does. Review UI changes with `--wide` screenshots.
- On the RGB565 surface, full-screen gradients show as coloured stripes and dithered flat fills as a diagonal texture: flat colours for large areas, gradients (dithered) only on small bars.
- The camera's Android 2.3 font has no ✓ or ✗ (they draw as boxes); ▲▼◀▶ and … work. Draw anything else as shapes (`Ui.mark`).
- The render thread blocks during self-test, loading and saving; `setBusy` paints the busy screen at once for that reason.

## The camera's card (FuFsys), found 2026-11-28

`/proc/mounts`: `FuFsys /mnt/sdcard fuse.FuFsys rw,nosuid,nodev,relatime,...` — Sony's FAT driver in user space over FUSE. It is the stock firmware, so a real camera should behave the same.

- **8.3 names only.** The camera sees `UCITY-~3.GBA` for `ucity-advance-v1.0.1.gba`, and names it creates come out upper case (`gbacam.log` → `GBACAM.LOG`, `saves` → `SAVES`). Lookups are case-insensitive. Long names that are not 8.3 cannot be opened under their long name. That was a FAT card (the emulator's 4 GB image), where every long name has a short alias. On exFAT (the user's real 128 GB card) there are no aliases, and a file with a long name is not listed at all: `balatro-gba-v0.3.0.gba` did not appear until it was renamed `BALATRO.GBA` (2026-11-28). Tell users to copy games under 8.3 names. Every name the app creates is 8.3: `NAME.sav`, `NAME.st1/.st2`, `NAME.tmp`, `gbacam.cfg/.tmp/.log/.old`, `keys.cfg`. The game list shows the title from each ROM header (12 bytes at 0xA0).
- **Rename onto an existing file fails.** Atomic writes therefore write `NAME.tmp`, fsync, close, try `rename`, and on failure delete the old file and rename again. Loading falls back to `NAME.tmp` when `NAME.ext` is missing (power lost between the two steps). Covered by a host test.
- **A file's size reaches the card only on close.** A log kept open and fsynced after every line was still 0 bytes after a power-off. The log is opened, written, fsynced and closed per line.
- Stopping QEMU (`emu.py stop`) after the app ran is like pulling the card mid-session: anything not closed is lost. Quit the app with MENU first when the card contents matter.

## Measured in the emulator (Phases 0–5, 2026-11-28)

These come from the test app on the emulator. The CPU features describe QEMU's Cortex-A5 model, not necessarily the real chip; the rest is the stock firmware's kernel and Android and should carry over.

- **Surface** 640x480, format 4 (RGB_565). 28 frames per second, `lockCanvas` 32–33 ms per frame, drawing the 640x480 bitmap and the text overlay about 0 ms.
- **Generated code runs.** Both a read+write+execute mapping and the W^X sequence (write, `mprotect` to read+execute, call, `mprotect` back, rewrite, call) returned the right values after `__builtin___clear_cache`. The kernel is Sony's own, so this should hold on the camera; confirm in Phase 7.
- **CPU** `ARMv7 Processor rev 1`, part `0xc05` (Cortex-A5), 4 online, page 4096. Features `swp half thumb fastmult vfp edsp vfpv3 vfpv3d16 tls`: **no NEON** in the emulated CPU. Build with `-mfpu=vfpv3-d16` (safe either way); check `/proc/cpuinfo` on a real camera before relying on NEON. The loop rate (571–724 M iterations/s) measures the Mac, not the camera.
- **Memory** MemTotal 204 MB, MemFree 2–7 MB, Cached about 90 MB, Java heap limit 24 MB. Keep ROMs and emulator state in native memory (map the ROM file), never in Java arrays.
- **Audio** `AudioTrack` (32768 Hz, mono, 16 bit, streaming) initialises; minimum buffer 3042 bytes. Writing one second of samples took 1.5 s and the playback head advanced 28672 samples, so the emulator consumes audio at close to real time. That is the stub hardware's pacing: nothing is played (see Sound above).
- **Keys** (scan code, key code): up 103/19, down 108/20, left 105/21, right 106/22, centre 232/23, MENU 514/82, AEL 532/0, Fn 520/0, C1 622/0, C2/trash 595/0, Playback 207/0. Shutter half press sends 516 and 517 together; a full press sends 516, 517, 518; release sends the ups in the same order. The rear wheel (528 clockwise, 529 counter-clockwise) and the top dial (host `.` = 525, `,` = 526) send a down and an up about 10 ms apart per step, so a game key needs a minimum hold of its own. MOVIE was not pressed (the emulator does not model recording and the camera can hang).
- **Key ownership.** With `dispatchKeyEvent` returning true for everything, no key (including centre, shutter and Playback) brought the camera UI up in the emulator. DoomCam reports that the centre button leaks on a real camera; keep it unmapped until Phase 7 checks it.
- **MENU** → `finish()` returns to the camera's Application menu. The camera's power switch closes the app (the camera comes back on the shooting screen); `onPause` runs first and writes the battery save.
- **Speed (QEMU on this Mac, not the camera):** Voxelburg gameplay 2.0–3.2 ms per frame with the recompiler, 9.6–14.1 ms with the interpreter; both hold 59.7–60.5 emulated fps. 26–29 frames a second reach the panel in "auto" skip. Sleeps overshoot by up to 10 ms (the guest kernel's 100 Hz tick).
- **Memory:** gpSP allocates its ROM buffer (up to 32 x 1 MB) and a 10.5 MB JIT cache in `retro_init`. Before `fe_unload` also deinitialised after a failed load, every failed load leaked both and the camera ran out after about ten.
- **Card writes.** `FileWriter.close()` reached the card image, but stopping QEMU right after a write may lose it: there is no `fsync`. Saves must call `FileDescriptor.sync()` (Phase 5).

## Not known yet

- CPU clock and NEON on the real chip.
- Whether apps may map executable memory on a real camera (same kernel, so very likely).
