#!/usr/bin/env bash
# Fetches open test ROMs into roms/ (ignored by Git). About 1 MB.
#   jsmolka/gba-tests (MIT): CPU, memory, BIOS, PPU and save-type tests with prebuilt ROMs.
set -euo pipefail
cd "$(dirname "$0")/.."

JSMOLKA_REV=a7113b67e63f83a9b321696ddd7042ccfad6c881
DEST=roms/jsmolka
mkdir -p "$DEST"
for f in arm/arm.gba thumb/thumb.gba memory/memory.gba bios/bios.gba nes/nes.gba \
         ppu/hello.gba ppu/shades.gba ppu/stripes.gba unsafe/unsafe.gba \
         save/none.gba save/sram.gba save/flash64.gba save/flash128.gba LICENSE; do
  out="$DEST/$(echo "$f" | tr / -)"
  [ -f "$out" ] && continue
  curl -fsSL -o "$out" "https://raw.githubusercontent.com/jsmolka/gba-tests/$JSMOLKA_REV/$f"
done
ls -l "$DEST"

# Open-source homebrew games, from the gbadev.org games list (gbadev-org/games), pinned.
#   uCity Advance (AntonioND, GPL-3.0-or-later): city builder with an SRAM save.
#   (The list's own hashes for it are stale; these are of the file at GAMES_REV.)
#   Attack on Voxelburg (MutantStargoat, GPL-3.0-or-later): voxel 3D, a heavy CPU load.
GAMES_REV=fa2a53895c130c37d4a49533f8f28b559b0618a8
DEST=roms/games
mkdir -p "$DEST"
fetch_game() { # entry file sha256
  local out="$DEST/$2"
  [ -f "$out" ] || curl -fsSL -o "$out" "https://raw.githubusercontent.com/gbadev-org/games/$GAMES_REV/entries/$1/$2"
  echo "$3  $out" | shasum -a 256 -c - >/dev/null || { echo "checksum mismatch: $out"; rm -f "$out"; exit 1; }
}
fetch_game ucity-advance ucity-advance-v1.0.1.gba c94413b46c45af5d4ba050f69a53db0df7a4bd5f58b13e347f64f8eed03cff7a
fetch_game attack-on-voxelburg voxelburg_jam.gba 9522f3e7a89640616c5397cf259785a85839692df9099a6caf73cc8a422a80ec
ls -l "$DEST"
