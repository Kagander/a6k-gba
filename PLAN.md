# Plan

Goal: play GBA games on a Sony α6000 at full speed with frame skipping, with saves that survive a power-off, developed against the A6K Emulator and then confirmed on a real camera.

Read [AGENTS.md](AGENTS.md) for the verified platform facts this plan builds on. Items marked **check** are assumptions made from memory on 2026-11-28 and must be confirmed before relying on them.

## Design

```
 camera buttons ──► GbaActivity (Java) ──► nativeKey()
                        │  SurfaceView, RGB_565, 640x480
                        │  display thread: nativeBlit(bitmap) → lockCanvas → drawBitmap 1:1
                        ▼
                 libgbacam.so (C)
                   frontend/   minimal libretro frontend: env, video, audio, input callbacks,
                               pacing, frame skip, scaler, save files
                   core/       one libretro GBA core, statically linked (fetched by setup.sh)
                        │
                 memory card:  /GBA/*.gba   /GBA/saves/*.sav   /GBA/states/   /GBA/gbacam.log
```

Decisions and the reasons for them:

1. **PlayMemories app, built like DoomCam.** It is the only proven way to run native code with the LCD and buttons on this camera. Copy DoomCam's build stages, manifest, key dispatch and the two camera broadcasts (all listed in AGENTS.md). DoomCam is GPL-2.0, as is this repository.
2. **A libretro frontend, not a core-specific port.** The glue then works with any libretro GBA core, and the same frontend builds on macOS as a headless test runner. The frontend needs only: `retro_set_environment` (pixel format, system and save directory, variables, log interface), `video_refresh`, `audio_sample_batch`, `input_poll`, `input_state`, `retro_load_game`, `retro_run`, `retro_get_memory_data/size(RETRO_MEMORY_SAVE_RAM)`, `retro_serialize/unserialize`.
3. **Core: gpSP ([libretro/gpsp](https://github.com/libretro/gpsp)) first.** A Cortex-A5 is slow, and gpSP's ARM dynamic recompiler was written for this class of CPU. Checked in Phase 1 (pinned at `5819380`): the fork has the ARM dynarec (`arm/arm_emit.h`, `arm_stub.S`; switchable at run time with the `gpsp_drc` option), builds as a pure interpreter without `HAVE_DYNAREC`, outputs RGB565, and carries an open replacement BIOS (`bios/open_gba_bios.bin`, used when `gpsp_bios` = `builtin` or no `gba_bios.bin` is found). **Fallback:** mGBA (libretro, MPL-2.0) is more accurate and has no dynarec; use it for the host test runner if gpSP's interpreter does not build on macOS arm64, and measure it on the camera in Phase 3 before ruling it out.
4. **Emulation and display on separate threads.** `lockCanvas` waits about 17 ms for the panel, so the panel shows about 30 frames per second while a GBA produces 59.73. The emulation thread runs the core at GBA speed against `CLOCK_MONOTONIC` and publishes the latest finished frame; the display thread takes whatever is newest. Rendering is skipped for frames nobody will show (frame skip 1 by default, automatic increase when the emulation thread falls behind).
5. **Scaling in C into a 640x480 RGB565 bitmap.** The panel's pixels are 4/3 as wide as they are high, so a correct 3:2 picture is **540x480**: exactly 3x vertically, 2.25x horizontally (every 4 source pixels become 9, through a 540-entry column table). Offer three modes: aspect (540x480, default), integer (480x320), stretch (640x480). **Check** the pixel shape on a real camera with a circle test pattern; the 4/3 figure comes from the emulator's 16:9 presentation.
6. **Everything large on the card.** gpSP reads the ROM itself, in 32 KB pages, into a buffer of up to 32 blocks of 1 MB (`ROM_BUFFER_SIZE` in `gpsp_config.h`) and swaps pages from the file when the buffer is smaller than the ROM. Nothing goes through the Java heap (its limit is 24 MB, and Android reports only a few MB free). If 32 MB of `malloc` is too much on the camera, lower `ROM_BUFFER_SIZE` and let it swap. Saves are written to the card when the game changes them (debounced, about 2 s after the last write), on pause and on exit, through a temporary file, `fsync` and `rename`, because the camera can lose power or shut itself down at any time.
7. **Sound last, and optional.** `AudioTrack` in streaming mode fed from the core's sample batches. The app must run correctly when the track fails to open or blocks, since the emulator may not model audio and the real camera is untested.

### Controls (first proposal)

Every rear button sits under the right thumb, so the two action buttons go to the right index finger.

| Camera | GBA |
| --- | --- |
| D-pad | D-pad |
| Shutter, full press | A |
| C1 | B |
| Top dial left / right | L / R (pulse, about 120 ms) |
| Rear wheel counter-clockwise / clockwise | L / R as well |
| AEL | Start |
| Fn | Select |
| Playback | Emulator menu (ROM list, save state, load state, scaling, frame skip) |
| Trash | Fast-forward while held |
| MENU | Save and quit to the camera |
| Centre button | Unused (it also reaches the camera UI) |
| Shutter, half press | Swallowed; try it as A if the full press feels slow |

Games that hold L or R cannot be played with dial pulses; add a remapping file (`/GBA/keys.cfg`) in Phase 5.

## Phases

Each phase ends with something observable. Write the result (date, what was measured, how) under the phase when it is done.

### Phase 0 — Toolchain and a test app on the LCD

Status: **done 2026-11-28, in the emulator.** `setup.sh`, `build.sh` and `tools/emu.py` work on this Mac. The test app installs through Sony-PMCA-RE over the virtual cable and starts from the Application menu. It draws the pattern at 28 fps through the RGB565 path, logs every button's scan code, and quits with MENU. Probes: generated code runs (RWX and W^X), 4 cores, no NEON in the emulated CPU, 204 MB RAM with little free, `AudioTrack` consumed at about real time. Details in AGENTS.md, "Measured in the emulator". Screendump: [docs/phase0-emulator.png](docs/phase0-emulator.png).

- `setup.sh` for macOS: NDK r16b (`android-ndk-r16b-darwin-x86_64.zip`, about 800 MB, x86_64 only, runs under Rosetta), build-tools 30.0.3 for macOS, an API 28 `android.jar`, Sony-PMCA-RE with the socket backend patch from `a6k-emulator/a6000-qemu/tools/pmca-socket/`. Everything goes into the ignored `toolchain/`. Tell the user the download sizes before running it.
- `build.sh`: the six DoomCam stages. If r16b's host tools fail under Rosetta, the fallback is Homebrew clang with `--target=armv7-none-linux-androideabi`, r16b's sysroot and `ld.lld`.
- `GbaActivity` with no core: draws a test pattern (colour bars, a circle, a frame counter) through the RGB_565 path and prints every key's scan code on screen and to the log.
- JNI probes, logged once at start: `mmap` of a page with `PROT_READ|PROT_WRITE|PROT_EXEC` plus a call into generated code; `/proc/cpuinfo` and `/proc/meminfo`; `sysconf(_SC_NPROCESSORS_ONLN)`; opening an `AudioTrack` and writing one second of tone.
- Install into a **clone** of the NAND, start the app from the camera's Application menu through the emulator's buttons, take a screendump.

Done when: the test pattern is on the emulated LCD, every mapped button shows its scan code, and the four probe results are written into AGENTS.md.

### Phase 1 — Frontend and core on the Mac

Status: **done 2026-11-28.** `host/test.sh` passes 33 checks (count as of the end of Phase 5): frame hashes of 13 jsmolka test ROMs and two homebrew games (one played with a key script), battery-save loading byte for byte, a save written by a game and reloaded, no rewrite of an unchanged save, no leftover temporary file, recovery of a save left as `.tmp`, a save state that resumes to a byte-identical machine state, all three scaling modes pixel by pixel, fixed and frontend-decided frame skip, a game after a failed load, a game switch in one process, and no state leaking from one game into the next. The uCity Advance title screen and Attack on Voxelburg gameplay look right ([docs/phase1-host.png](docs/phase1-host.png)). The frontend also compiles with the NDK's GCC 4.9 for the camera.

Results and notes:

- gpSP's interpreter passes jsmolka `memory` and `save/none` and draws `ppu/hello`, `shades` and `stripes` correctly. It fails `arm` at test 225, `thumb` at 211, `sram`, `flash64` and `flash128` at test 6 (a halfword store to the 8-bit save bus should keep one byte), and `bios`, `nes` and `unsafe` at test 1 (the open BIOS and out-of-spec accesses). These are the core's accuracy limits, pinned in the hashes so any change shows. Games rarely depend on them; watch for them if a game misbehaves.
- Host speed (Apple Silicon, interpreter, `-O2`): uCity title 148x real time, Voxelburg gameplay 38x. Only relative numbers matter here; Voxelburg is the heavy benchmark for Phases 2–4.
- Battery saves are always the core's full 128 KB block (`<rom>.sav`), like RetroArch's gpSP saves.
- A save state is 426 KB.
- `fe_save_poll` compares the 128 KB save block with the last written copy on each call. On the camera call it once per displayed frame or less.

- `jni/frontend/` in portable C: libretro callbacks, ROM loading, save file handling, the scaler, frame skip logic. No Android headers in these files.
- `host/Makefile`: builds the frontend and the core (interpreter) into a command-line runner: `gbarun ROM --frames N --keys SCRIPT --ppm OUT`.
- Test ROMs fetched by a script into the ignored `roms/`: open test suites (for example jsmolka's gba-tests and the mGBA suite) and one open-source homebrew game. **Check** each one's licence before naming it in the README.
- `host/test.sh`: runs the ROMs for a fixed number of frames and compares frame hashes with stored ones; a save test that writes SRAM, restarts and reads it back; a scaler test for the three modes.

Done when: `host/test.sh` passes and a PPM of a homebrew title screen looks right.

### Phase 2 — The core on the camera, interpreter only

Status: **done 2026-11-28, in the emulator** (built together with Phases 3–5, with the dynarec compiled in and switchable). The same frontend and gpSP run on the emulated camera, and all 15 test ROMs give the Mac's interpreter hashes exactly (on-camera self-test). Interpreter cost in QEMU on this Mac: 1.1 ms per frame for the CPU tests, 2.1 ms for the uCity title, 9.6 ms in the self-test's Voxelburg run and 14.1 ms during live Voxelburg play, still at full speed. QEMU's speed says little about the real camera's. Found on the way: the camera sees only 8.3 names on the card, and gpSP kept its converted palette across game loads (patched, below).

- `jni/Android.mk` builds the same frontend plus `jni/android/` (JNI entry points, bitmap blit, logging) and the core without the dynarec, `-O2 -mcpu=cortex-a5 -mfpu=vfpv3-d16` (NEON only if Phase 0 found it).
- Single thread for now: run one frame, blit, post. ROM path fixed to the first `.gba` under `/GBA`.
- A card image `GBA.img` for the emulator holding the test ROMs (make it with the emulator's card tools; keep it out of Git).
- Per-phase timing in the log every 300 frames, like DoomCam: core, scale, lock, draw, post.

Done when: a homebrew title screen is on the emulated LCD and the log shows the milliseconds per emulated frame. That number decides how much Phase 4 matters.

### Phase 3 — Input, threads, pacing

Status: **done 2026-11-28, in the emulator, except the mGBA comparison** (not built). Voxelburg played from the camera's buttons: AEL (Start) and the shutter (A) through the title, d-pad steering, the shutter firing, the wheel as L/R. The emulation thread (`jni/android/emu_thread.c`) paces to 59.73 Hz and holds 59.7–60.5 fps; in "auto" it renders a frame whenever the previous one was skipped and it is on time, so 26–29 frames a second are drawn and shown on the panel (its limit is about 28). A frame counts as late only when a whole frame late, because sleeps on the camera's kernel overshoot by up to 10 ms; with a half-frame threshold only 15–19 frames were drawn. Trash held = fast-forward (369 fps measured). MENU quits; the process is killed on quit, as DoomCam does. Pausing (menu, `onPause`) writes the battery save.

- Key mapping from the table above; dial pulses with timed release.
- Emulation thread and display thread as in design point 4; frame skip fixed at 1, then automatic.
- Pause on `onPause`, resume cleanly, release everything on exit. A libretro core can usually be unloaded and loaded again in one process; if gpSP cannot, kill the process on exit as DoomCam does.
- Measure mGBA here too if it builds, so the core choice rests on numbers.

Done when: a homebrew game is playable in the emulator with the camera's buttons, and the log reports emulated frames per second, shown frames per second and the skip level.

### Phase 4 — Dynarec

Status: **done 2026-11-28, in the emulator.** gpSP's ARM recompiler runs in the app (default on; menu "Recompiler", applied at the next game start). The on-camera self-test (`tools/stage-card.sh --selftest`) runs every test ROM with both cores: 30 of 30 match. The recompiler shows the interpreter's exact frame for 12 of 15 ROMs. Thumb, uCity and Voxelburg differ because its timing differs slightly: the games look the same (compared side by side), and the Thumb test fails at 225 instead of 211. Its own hashes for those three are pinned as a fifth column in `host/expected-hashes.txt` and were identical on every run. Speed in QEMU: Voxelburg 2.0–3.2 ms per frame against 9.6–14.1 ms for the interpreter (about 4.7x); CPU tests 0.6 against 1.1 ms. Real-camera numbers are Phase 7.

- Build gpSP with its ARM dynarec. Needs executable memory (Phase 0 probe) and correct cache flushes (`cacheflush` syscall / `__clear_cache`).
- Run the Phase 1 test ROMs on the camera build and compare frame hashes with the interpreter's.
- QEMU translates the generated code again, so the emulator's speed gain says little about the real camera's. Record both when a camera run exists.

Done when: the test ROM hashes match and the timing log shows the gain.

### Phase 5 — Being a usable app

Status: **done 2026-11-28, in the emulator, except EEPROM saves** (no open test ROM for them yet). Checked with the emulated camera's buttons: the game list shows each ROM's header title (the camera only sees 8.3 file names) and preselects the last game; the emulator menu on Playback (resume, two save-state slots, scale, frame skip, recompiler, speed overlay, choose another game, quit) works; all three scale modes; a battery save written 2.3 s after the game changed it; a save state saved, overwritten, and loaded both in the same session and after quitting and starting the app again; settings and the last game survive quit and power-off; `keys.cfg` remapping (centre button as Start) works. SRAM, Flash 64K and Flash 128K saves are written by the self-test ROMs. Screenshots: [docs/phase5-emulator.png](docs/phase5-emulator.png).

Card facts found here (the card is mounted through Sony's FUSE driver FuFsys; details in AGENTS.md): 8.3 names only; renaming onto an existing file fails, so saves remove the old file first and recover from `NAME.tmp` if power fails in between; a file's size reaches the card only when it is closed, so the log is written line by line with open, write, fsync, close.

- ROM list drawn with Canvas (d-pad to move, A to start), remembering the last ROM in a small file on the card.
- Battery saves as in design point 6. Check the common save types with test ROMs: SRAM, Flash 64K and 128K, EEPROM.
- Save states in two slots per game, from the emulator menu.
- Emulator menu on Playback: resume, save state, load state, scaling mode, frame skip, key remapping, quit.
- App icon and label without any console maker's marks.

Done when: start a game, save in game, quit with MENU, power the camera off and on, start the app, and the save is there. The same for a save state.

### Phase 6 — Sound

Status: **closed 2026-11-28: Android apps cannot play sound on this camera.** Firmware 3.21's AudioFlinger (`/system/lib/libaudioflinger.so`) has only the generic hardware built in, which writes to `/dev/eac` (the audio device of Google's Android emulator), and falls back to the stub hardware when that is missing. The stub throws the samples away while pacing them at about real time. The A6K Emulator runs the same firmware and logs it at every boot: `W/AudioHardwareInterface: Using stubbed audio hardware. No sound will be produced.` Sony's `libaudio.so` is not an audio output at all: it only passes microphone settings (`microphone-enable`, wind noise reduction) to the camera daemon over SDCom IPC. An `AudioTrack` output was built and tried: in the emulator the track opened and was consumed (about 20,000 samples a second); on the user's α6000 the track also opened without an error, and nothing was heard. It was removed again, before it was pushed, so that the menu does not offer a setting that cannot work.

The only route left would be the camera's own (non-Android) audio path, which plays movie sound in Playback through the main firmware. Nothing is known about driving it from an app, and the emulator does not model the camera's audio, so any attempt could only be tested on the real camera. Not planned.

- `AudioTrack` at the rate the core reports, written from the emulation thread through a small ring buffer; drop samples rather than block.
- A setting to turn it off; off automatically when the track does not open.
- In the emulator: find out whether anything consumes the samples. If the audio device is not modelled, note it and leave the emulator alone unless the user wants sound there.

Done when: sound plays on a real camera, or the reason it cannot is written down.

### Phase 7 — Real camera

Status: **started 2026-11-28: works on a real camera.** The app installed on the user's α6000 with stock Sony-PMCA-RE over USB, started from the Application menu, and plays Pokémon FireRed with the default settings (recompiler on), so the native library loads on the real firmware. The log on the card (`GBA/gbacam.log`) has not been read yet; it shows whether the recompiler ran and the frame rate. The camera stays on its "Application download" screen after the install until the USB cable is unplugged. On macOS, with the camera in mass-storage mode, the installer needs `sudo` to take the USB interface from the disk driver (eject the card first). Not yet measured or checked: the items of the checklist below.

- Install with stock Sony-PMCA-RE over USB (steps in DoomCam's README).
- Checklist: starts from the Application menu; picture shape correct (circle pattern); every mapped button; frames per second from `/GBA/gbacam.log`; a 20-minute session without a reboot or auto power off; save survives pulling the battery. (Sound: none, see Phase 6.)
- Feed the results back: pixel shape, CPU numbers, any key that the camera UI also receives.

Done when: the checklist is filled in under this heading.

## Risks

| Risk | Sign | Answer |
| --- | --- | --- |
| The CPU is too slow even with the dynarec | Phase 4 log below 60 emulated frames per second | Higher frame skip, sound off, gpSP's idle-loop options; accept less than full speed for heavy games |
| Apps may not map executable memory | Phase 7 probe fails on the real camera (it passed in the emulator) | Turn "Recompiler" off in the menu; the interpreter is the fallback |
| The real chip has no NEON | `/proc/cpuinfo` on the camera | Already assumed: build with `-mfpu=vfpv3-d16` |
| A symbol missing from Android 2.3's libc | `UnsatisfiedLinkError` at load | List imports with `readelf -Ws`, compare with the guest's `/android/system/lib/libc.so`, replace the calls |
| The emulator's GPU or surface path misdraws the app | Black or wrong picture with correct log timings | Use the emulator's `A6K_P3D_LOG` and `A6K_SH_DUMP` aids; fix in a6k-emulator |
| The camera shuts down mid-game | Lost progress | Debounced saves and atomic writes (design point 6); `APO/NO` broadcast |
| The centre button leaks to the camera UI | Camera menu opens in game | Unmapped by default; it did not leak in the emulator |
| The recompiler crashes or misdraws a game on the real chip | Different picture or a crash with the recompiler only | Turn it off in the menu; run the self-test on the camera |

## Open questions for the user

- Is a real α6000 available for Phase 7, and may apps be installed on it?
- Is sound wanted, or is silent play acceptable for a first release?
- Should the repository go to GitHub, and public or private?
