# a6k-gba

A Game Boy Advance emulator for the Sony α6000, packaged as a PlayMemories Camera App (Android 2.3.7, ARMv7). It is developed and tested against the [A6K Emulator](https://github.com/Kagander/a6k-emulator), and it runs on a real camera.

**Status: Phases 0–5 done in the emulator, and it works on a real α6000: installed with Sony-PMCA-RE, started from the Application menu, Pokémon FireRed playing (2026-11-28). The rest of the real-camera checklist is still open. There is no sound, and there cannot be through Android: the camera's Android has no audio output (see PLAN.md, Phase 6).** Games run at full speed in the emulated camera with gpSP's ARM recompiler, are played with the camera's buttons, and keep battery saves and save states on the memory card. [PLAN.md](PLAN.md) has the design and every phase's results; [AGENTS.md](AGENTS.md) has the working rules, the commands and the platform facts.

![Game list, emulator menu, a game with the speed overlay, and the controls page, as the camera's 16:9 panel shows them](docs/ui.png)

| On a real α6000 | In the A6K Emulator |
| --- | --- |
| ![Pokémon FireRed running on a real α6000's screen](docs/real-camera-firered.jpg) | ![Pokémon FireRed in a battle, running in the A6K Emulator's workbench](docs/emulator-firered.jpg) |

## How it works

A small Android activity owns the camera's LCD and buttons. A native library holds a minimal libretro frontend and the [gpSP](https://github.com/libretro/gpsp) core (with its ARM recompiler) linked in. An emulation thread runs the core at the GBA's 59.73 Hz and renders about every other frame (the panel shows about 28 a second); the display thread scales the newest frame in C into a 640x480 RGB565 bitmap that matches the camera's surface. ROMs, saves, states, settings and the log live on the memory card.

## Using it

1. Build it (below) or take a built `A6KGBA.apk`, and install it like any PlayMemories app with [Sony-PMCA-RE](https://github.com/ma1co/Sony-PMCA-RE) (`pmca-console.py install -f A6KGBA.apk`).
2. Copy games to a folder `GBA` at the root of the memory card (subfolders one level down work too). The `._` files macOS leaves next to copied files are ignored. **Give every game a short 8.3 name** (up to 8 letters or digits, then `.GBA`, such as `FIRERED.GBA`): the camera sees only 8.3 names. On a FAT card (32 GB and smaller) a long name still shows up under its short alias (`UCITY-~3.GBA`), but on an exFAT card (64 GB and larger) a game with a long name does not show up at all. The game list shows each game's title from its header, so short file names lose nothing.
3. On the camera: MENU → Application → Application List → A6K GBA.

| Camera | Game |
| --- | --- |
| D-pad | D-pad |
| Shutter (full press) | A |
| C1 | B |
| AEL | Start |
| Fn | Select |
| Top dial, rear wheel | L / R (a short press per click) |
| Trash (hold) | Fast-forward |
| Playback | Emulator menu: resume, save and load state (2 slots), scale, frame skip, recompiler, speed overlay, controls, other game, quit |
| MENU | Save and quit |

In the menus: d-pad to move, left/right to change a value (on Save state and Load state it picks the slot), shutter or AEL to choose, Playback or C1 to go back. The same table is in the app: press Fn in the game list, or choose Controls in the emulator menu.

On the card, under `GBA/`: `saves/NAME.sav` (battery saves, 128 KB, written about 2 s after the game saves and when pausing), `states/NAME.st1`, `.st2`, `gbacam.cfg` (settings), `keys.cfg` (optional remapping, one `SCANCODE ACTION` per line; scan codes in AGENTS.md), `gbacam.log` and `gbacam.old` (this and the previous session's log; there is no adb on the camera). gpSP looks for a `gba_bios.bin` in `GBA/` and otherwise uses its built-in open BIOS (only the built-in one has been tried).

## Building and testing

Needs macOS on Apple Silicon (Rosetta for the old NDK tools) and a JDK; see AGENTS.md for the details.

```sh
./setup.sh                    # toolchain (about 940 MB download) and the pinned, patched gpSP
./build.sh                    # -> A6KGBA.apk
tools/fetch-test-roms.sh      # open test ROMs into roms/
host/test.sh                  # frontend and core tests on the Mac
```

`tools/emu.py` drives the A6K Emulator headless (install, buttons, screendumps, logcat, card images), and `tools/stage-card.sh --selftest` puts an on-camera self-test on the card that checks every test ROM's picture with both the interpreter and the recompiler.

## What is not in this repository

No ROMs, no BIOS image, no camera firmware. Use homebrew and test ROMs, or dumps of cartridges you own. `tools/fetch-test-roms.sh` downloads the open test ROMs used by the tests: [jsmolka/gba-tests](https://github.com/jsmolka/gba-tests) (MIT), and from the [gbadev.org games list](https://github.com/gbadev-org/games) *uCity Advance* by AntonioND and *Attack on Voxelburg* by MutantStargoat (both GPL-3.0-or-later).

## Credits

[gpSP](https://github.com/libretro/gpsp) (Exophase, notaz and the libretro contributors) is the emulator core. [DoomCam](https://github.com/EfelerGibi/A6000-DOOM) showed how to build, sign and run a native game on this camera, and [ma1co](https://github.com/ma1co)'s Sony-PMCA-RE and OpenMemories projects made camera apps possible at all.

## Licence

GPL-2.0. See [LICENSE](LICENSE). gpSP is GPL-2.0-or-later; the patch in `patches/gpsp/` is under the same licence.
