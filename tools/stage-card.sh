#!/usr/bin/env bash
# Puts the open test games and, with --selftest, the on-camera self-test onto the
# emulator's card clone (.emu/card.img). The VM must be stopped.
#
#   tools/stage-card.sh               games into /GBA
#   tools/stage-card.sh --selftest    also /GBA/selftest: host/expected-hashes.txt with
#                                     "mode both", the ROMs and the key scripts. The app runs
#                                     it at start and writes GBA/selftest/result.txt.
#   tools/stage-card.sh --no-selftest removes /GBA/selftest again
#
# The camera mounts the card as FAT with 8.3 short names only (it sees UCITY-~3.GBA for
# ucity-advance-v1.0.1.gba), so everything is copied under an 8.3 name.
set -euo pipefail
cd "$(dirname "$0")/.."
EMU="python3 tools/emu.py"
[ -d roms/games ] || { echo "run tools/fetch-test-roms.sh first"; exit 1; }

S=$(mktemp -d)
trap 'rm -rf "$S"' EXIT
mkdir -p "$S/games" "$S/selftest"
cp roms/games/ucity-advance-v1.0.1.gba "$S/games/UCITY.GBA"
cp roms/games/voxelburg_jam.gba "$S/games/VOXEL.GBA"
cp roms/jsmolka/ppu-hello.gba "$S/games/HELLO.GBA"
$EMU card-put "$S"/games/*.GBA --dest GBA

case "${1:-}" in
--selftest)
  # 8.3 names: jsmolka "ppu-hello.gba" -> HELLO.GBA, games by a fixed short name,
  # key scripts NAME.KEY; the list's paths are rewritten to match.
  python3 - "$S/selftest" <<'EOF'
import os, re, shutil, sys
out = sys.argv[1]
short = {"ucity-advance-v1.0.1.gba": "UCITY.GBA", "voxelburg_jam.gba": "VOXEL.GBA"}
lines = ["# From host/expected-hashes.txt by tools/stage-card.sh (8.3 names)", "mode both"]
for line in open("host/expected-hashes.txt"):
    if line.startswith("#") or not line.strip():
        continue
    rom, frames, keys, h, *drc = line.split()
    base = os.path.basename(rom)
    name = short.get(base) or (base.split("-", 1)[-1].split(".")[0][:8].upper() + ".GBA")
    shutil.copy(rom, os.path.join(out, name))
    k = "-"
    if keys != "-":
        k = re.sub(r"[^A-Z0-9]", "", os.path.basename(keys).split(".")[0].upper())[:8] + ".KEY"
        shutil.copy(keys, os.path.join(out, k))
    lines.append(" ".join([name, frames, k, h] + drc))
open(os.path.join(out, "selftest.txt"), "w").write("\n".join(lines) + "\n")
EOF
  $EMU card-rm GBA/selftest
  $EMU card-put "$S"/selftest/* --dest GBA/selftest
  ;;
--no-selftest)
  $EMU card-rm GBA/selftest
  ;;
esac
$EMU card-ls GBA
