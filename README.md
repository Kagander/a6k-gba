# a6k-gba

A Game Boy Advance emulator for the Sony α6000, packaged as a PlayMemories Camera App (Android 2.3.7, ARMv7). It is developed and tested against the [A6K Emulator](https://github.com/Kagander/a6k-emulator) before it goes on a real camera.

**Status: Phase 1 done.** The toolchain builds a test app that runs in the emulator (Phase 0). The libretro frontend and the gpSP core run as a test runner on the Mac and pass the host tests (Phase 1). The core is not on the camera yet. [PLAN.md](PLAN.md) holds the design and the phases; [AGENTS.md](AGENTS.md) holds the working rules, the build and test commands, and the measurements.

![Phase 0 test app in the emulator](docs/phase0-emulator.png)

## Idea in one paragraph

A small Android activity owns the camera LCD and buttons. A native library contains a minimal libretro frontend and one statically linked GBA core (gpSP first, for its ARM dynarec). The core produces 240x160 RGB565 frames; the native side scales them into a 640x480 RGB565 bitmap that matches the camera's surface, so the Java side only copies. ROMs and saves live on the memory card.

## What is not in this repository

No ROMs, no BIOS image, no camera firmware. Use homebrew and test ROMs, or dumps of cartridges you own. `tools/fetch-test-roms.sh` downloads the open test ROMs used by the host tests: [jsmolka/gba-tests](https://github.com/jsmolka/gba-tests) (MIT), and from the [gbadev.org games list](https://github.com/gbadev-org/games) *uCity Advance* by AntonioND and *Attack on Voxelburg* by MutantStargoat (both GPL-3.0-or-later).

## Licence

GPL-2.0. See [LICENSE](LICENSE). Third-party cores keep their own licences (gpSP: GPL-2.0-or-later; mGBA: MPL-2.0).
