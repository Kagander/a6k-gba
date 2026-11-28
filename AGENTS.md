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
- This Mac: Apple Silicon, Rosetta works (`arch -x86_64 true`), JDK 21 at `/usr/bin/java`, Homebrew `ld.lld` present, no Android SDK or NDK installed.

## Not known yet

- CPU clock, whether the cores have NEON, how much RAM Android has free, and how many cores Android may use on the real camera. Read `/proc/cpuinfo` and `/proc/meminfo` from the emulator's guest shell; the clock needs a real camera or the firmware's clock setup.
- Whether an app may map writable and executable memory (the dynarec needs it).
- Whether NDK r16b's macOS tools and build-tools 30.0.3 run correctly under Rosetta with JDK 21.
- Sound output.
