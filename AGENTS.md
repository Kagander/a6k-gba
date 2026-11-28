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
- **Sound.** DoomCam has none. Whether `AudioTrack` reaches the camera speaker is unknown.

From the emulator workspace:

- The SoC model is a four-core Cortex-A5. The emulator runs DoomCam at 27–29 frames per second; a real camera is reported at about 26.
- The LCD's pixels are not square: the emulator shows the 640x480 frame at 16:9, so one pixel is 4/3 as wide as it is high.
- Install path in the emulator: Sony-PMCA-RE with the socket backend in `a6k-emulator/a6000-qemu/tools/pmca-socket/`, or the workbench's APK install (`pm install -r`; not yet tried with a real APK).
- Launching an app headless (`monkey`, `am`) does not hand the display over; apps must be started from the camera's Application menu with button presses.
- This Mac: Apple Silicon, Rosetta works, JDK 21 at `/usr/bin/java`, Homebrew `ld.lld` present. NDK r16b and build-tools 30.0.3 run under Rosetta (see below).

## Build and test (Phase 0, 2026-11-28)

```sh
./setup.sh                                  # once: toolchain/ (about 940 MB download, 3 GB on disk)
./build.sh                                  # -> A6KGBA.apk
python3 tools/emu.py start                  # headless engine on clones in .emu/ (about 20 s to the shooting screen)
python3 tools/emu.py install A6KGBA.apk     # Sony-PMCA-RE over the virtual USB cable, about 1 minute
python3 tools/emu.py key menu               # then up / left / down / ok as needed, see below
python3 tools/emu.py shot .emu/x.png        # LCD screendump
python3 tools/emu.py logcat gbacam          # new Android log lines with that tag
python3 tools/emu.py stop; python3 tools/emu.py card-ls GBA
```

Host tests (Phase 1), no emulator needed:

```sh
tools/fetch-test-roms.sh                    # once: jsmolka tests + two open-source games into roms/ (3 MB)
host/test.sh                                # builds host/build/gbarun and runs all checks
host/test.sh --update                       # after an intended core or frontend change: new frame hashes
host/build/gbarun ROM --frames N --keys F --ppm OUT.ppm --scaled OUT640.ppm   # see the top of host/gbarun.c
```

- Code layout: `jni/frontend/` is portable C (libretro host, saves, states, scaler) shared by the app and `host/gbarun.c`; `jni/android/` is the JNI and Android side; `jni/core/gpsp` is the core, cloned and pinned by `setup.sh`, ignored by Git. Do not edit the core in place; if it needs a change, keep it as a patch file in this repository and apply it from `setup.sh`.
- `host/expected-hashes.txt` pins what every test ROM shows after a fixed number of frames. A hash change after a frontend change is a bug unless it was intended; look at the PPMs before running `--update`.
- `sips -s format png X.ppm --out X.png` turns runner output into images.

- `tools/emu.py` runs the app bundle's engine (`a6k-emulator/A6K Emulator.app/Contents/Resources/Engine`) with the app's own arguments plus a QMP socket and `usb-socket=127.0.0.1:7653`. By default it clones (`cp -c`) `camera-before-doom-20261128-121023.nand` and `Virtual SD 4 GB before-capture-20261127.img` from the app's data folder into `.emu/`, never the live `camera.nand` or the card the app has open. `start --fresh` re-clones. It can run while the user's app is running.
- Starting the app: MENU opens on the last used tab. From the Playback tab: `key up left` reaches the Application tab, `key down ok` opens Application List, the app is the first entry, `key ok` starts it. Screenshot between steps; the menu remembers its position.
- **ndk-build** r16b refuses an arm64 host. `build.sh` runs it through `arch -x86_64 /bin/bash`.
- **d8 2.1.7 with JDK 21** crashes (`NullPointerException … String.length()`) on any inner or anonymous class: javac 21 gives their constructors a `MethodParameters` entry without a name. Use static nested classes and pass the outer object explicitly, or install a JDK 17.
- The card file appears as `GBA/GBACAM.LOG` (8.3 upper case) when the image is mounted on the Mac.

## Measured in the emulator (Phase 0, 2026-11-28)

These come from the test app on the emulator. The CPU features describe QEMU's Cortex-A5 model, not necessarily the real chip; the rest is the stock firmware's kernel and Android and should carry over.

- **Surface** 640x480, format 4 (RGB_565). 28 frames per second, `lockCanvas` 32–33 ms per frame, drawing the 640x480 bitmap and the text overlay about 0 ms.
- **Generated code runs.** Both a read+write+execute mapping and the W^X sequence (write, `mprotect` to read+execute, call, `mprotect` back, rewrite, call) returned the right values after `__builtin___clear_cache`. The kernel is Sony's own, so this should hold on the camera; confirm in Phase 7.
- **CPU** `ARMv7 Processor rev 1`, part `0xc05` (Cortex-A5), 4 online, page 4096. Features `swp half thumb fastmult vfp edsp vfpv3 vfpv3d16 tls`: **no NEON** in the emulated CPU. Build with `-mfpu=vfpv3-d16` (safe either way); check `/proc/cpuinfo` on a real camera before relying on NEON. The loop rate (571–724 M iterations/s) measures the Mac, not the camera.
- **Memory** MemTotal 204 MB, MemFree 2–7 MB, Cached about 90 MB, Java heap limit 24 MB. Keep ROMs and emulator state in native memory (map the ROM file), never in Java arrays.
- **Audio** `AudioTrack` (32768 Hz, mono, 16 bit, streaming) initialises; minimum buffer 3042 bytes. Writing one second of samples took 1.5 s and the playback head advanced 28672 samples, so the emulator consumes audio at close to real time. Whether the real speaker plays it is unknown.
- **Keys** (scan code, key code): up 103/19, down 108/20, left 105/21, right 106/22, centre 232/23, MENU 514/82, AEL 532/0, Fn 520/0, C1 622/0, C2/trash 595/0, Playback 207/0. Shutter half press sends 516 and 517 together; a full press sends 516, 517, 518; release sends the ups in the same order. The rear wheel (528 clockwise, 529 counter-clockwise) and the top dial (host `.` = 525, `,` = 526) send a down and an up about 10 ms apart per step, so a game key needs a minimum hold of its own. MOVIE was not pressed (the emulator does not model recording and the camera can hang).
- **Key ownership.** With `dispatchKeyEvent` returning true for everything, no key (including centre, shutter and Playback) brought the camera UI up in the emulator. DoomCam reports that the centre button leaks on a real camera; keep it unmapped until Phase 7 checks it.
- **MENU** → `finish()` returns to the camera's Application menu.
- **Card writes.** `FileWriter.close()` reached the card image, but stopping QEMU right after a write may lose it: there is no `fsync`. Saves must call `FileDescriptor.sync()` (Phase 5).

## Not known yet

- CPU clock and NEON on the real chip.
- Whether sound reaches the real speaker.
- Whether apps may map executable memory on a real camera (same kernel, so very likely).
