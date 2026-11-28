#!/usr/bin/env bash
# Host tests for the frontend and the core (Phase 1).
#   host/test.sh            run all checks
#   host/test.sh --update   rewrite host/expected-hashes.txt from the current build
# Needs tools/fetch-test-roms.sh to have run. Scratch files go to host/build/test/.
set -uo pipefail
cd "$(dirname "$0")/.."

RUN=host/build/gbarun
ROMS=roms/jsmolka
EXPECTED=host/expected-hashes.txt
T=host/build/test
fail=0

make -s -C host >/dev/null || { echo "build failed"; exit 1; }
[ -d "$ROMS" ] || { echo "no test ROMs: run tools/fetch-test-roms.sh"; exit 1; }
rm -rf "$T" && mkdir -p "$T/saves"

ok()  { echo "ok    $*"; }
bad() { echo "FAIL  $*"; fail=1; }

# 1. Frame hashes. Each line of $EXPECTED: ROM FRAMES KEYS HASH (KEYS "-" = no input).
#    The hash pins what each ROM shows after FRAMES frames today, including the tests
#    gpSP fails (see PLAN.md, Phase 1); a change means the core or the frontend behaves
#    differently. --update rewrites the hashes and keeps the ROM, frame and key columns.
run_hash() { # rom frames keys
  local k=()
  [ "$3" != - ] && k=(--keys "$3")
  "$RUN" "$1" --frames "$2" ${k[@]+"${k[@]}"} --save-dir "$T/saves" --quiet | awk '/^final hash/{print $3}'
}
if [ "${1:-}" = --update ]; then
  tmp=$(mktemp)
  while IFS= read -r line; do
    case "$line" in ''|'#'*) echo "$line" >> "$tmp"; continue;; esac
    read -r rom frames keys _ drc <<< "$line"
    echo "$rom $frames $keys $(run_hash "$rom" "$frames" "$keys")${drc:+ $drc}" >> "$tmp"
  done < "$EXPECTED"
  mv "$tmp" "$EXPECTED"
  cat "$EXPECTED"
  exit 0
fi
while read -r rom frames keys want _; do
  case "$rom" in ''|'#'*) continue;; esac
  if [ ! -f "$rom" ]; then bad "missing $rom (run tools/fetch-test-roms.sh)"; continue; fi
  got=$(run_hash "$rom" "$frames" "$keys")
  [ "$got" = "$want" ] && ok "hash $(basename "$rom") after $frames frames" || bad "hash $(basename "$rom"): got $got, expected $want"
done < "$EXPECTED"

# 2. Battery save round trip: a save file is loaded into the core unchanged, kept
#    unchanged by a ROM that never touches it, and the file is not rewritten.
mkdir -p "$T/rt"
cp "$ROMS/ppu-hello.gba" "$T/rt/rt.gba"
python3 -c "import os;open('$T/rt/rt.sav','wb').write(os.urandom(131072))"
want=$(python3 -c "
d=open('$T/rt/rt.sav','rb').read();h=1469598103934665603
for b in d: h=((h^b)*1099511628211)&0xFFFFFFFFFFFFFFFF
print('%016x'%h)")
before=$(stat -f %m "$T/rt/rt.sav")
out=$("$RUN" "$T/rt/rt.gba" --frames 120 --save-dir "$T/rt" --save-hash --quiet)
loaded=$(echo "$out" | awk '/^save loaded/{print $4}')
final=$(echo "$out" | awk '/^save final/{print $4}')
[ "$loaded" = "$want" ] && ok "save loads byte for byte" || bad "save loaded hash $loaded, file $want"
[ "$final" = "$want" ] && ok "save unchanged by a ROM that does not write it" || bad "save final hash $final, file $want"
[ "$(stat -f %m "$T/rt/rt.sav")" = "$before" ] && ok "unchanged save not rewritten" || bad "unchanged save was rewritten"

# 2b. Power lost between removing the old save and renaming the new one leaves only
#     NAME.tmp (the camera's FAT mount cannot rename onto an existing file): it is used.
mv "$T/rt/rt.sav" "$T/rt/rt.tmp"
out=$("$RUN" "$T/rt/rt.gba" --frames 10 --save-dir "$T/rt" --save-hash --quiet)
[ "$(echo "$out" | awk '/^save loaded/{print $4}')" = "$want" ] && [ -f "$T/rt/rt.sav" ] && [ ! -e "$T/rt/rt.tmp" ] \
  && ok "a save left as .tmp is recovered" || bad "a save left as .tmp was not recovered"

# 3. A ROM that writes its save memory leaves a file that loads back identically.
rm -f "$T/saves/save-flash64.sav"
out1=$("$RUN" "$ROMS/save-flash64.gba" --frames 120 --save-dir "$T/saves" --save-hash --quiet)
written=$(echo "$out1" | awk '/^save final/{print $4}')
[ -f "$T/saves/save-flash64.sav" ] && ok "flash64 save file written" || bad "flash64 save file missing"
[ ! -e "$T/saves/save-flash64.tmp" ] && ok "no temporary file left" || bad "temporary save file left behind"
out2=$("$RUN" "$ROMS/save-flash64.gba" --frames 1 --save-dir "$T/saves" --save-hash --quiet)
reloaded=$(echo "$out2" | awk '/^save loaded/{print $4}')
[ "$reloaded" = "$written" ] && ok "flash64 save reloads identically" || bad "flash64 save reloaded $reloaded, written $written"

# 4. Save state: a state taken at frame 100 and run for 200 more frames gives the same
#    complete machine state (CPU, memory, timers, sound) as a straight run to frame 300.
#    Keys are pressed on both sides of the split so input reaches the saved state.
printf '50 60 A\n150 160 START\n' > "$T/keys1"
printf '50 60 START\n' > "$T/keys2"      # frames 150..159 of the straight run
"$RUN" "$ROMS/ppu-hello.gba" --frames 300 --keys "$T/keys1" --save-dir "$T/saves" \
       --state-save "$T/at100.state@100" --quiet >/dev/null
"$RUN" "$ROMS/ppu-hello.gba" --frames 300 --keys "$T/keys1" --save-dir "$T/saves" \
       --state-save "$T/straight300.state@300" --quiet >/dev/null
"$RUN" "$ROMS/ppu-hello.gba" --frames 200 --keys "$T/keys2" --save-dir "$T/saves" \
       --state-load "$T/at100.state" --state-save "$T/resumed300.state@200" --quiet >/dev/null
if [ -s "$T/straight300.state" ] && cmp -s "$T/straight300.state" "$T/resumed300.state"; then
  ok "state at 100 + 200 frames = straight 300 frames ($(stat -f %z "$T/straight300.state") bytes, identical)"
else
  bad "resumed state differs from the straight run"
fi
cmp -s "$T/at100.state" "$T/straight300.state" && bad "state test is blind: states at 100 and 300 are equal" \
  || ok "states at 100 and 300 differ (the test can see a difference)"

# 5. Scaler: every mode, pixel by pixel, on the gradient test (distinct columns).
for mode in aspect integer stretch; do
  "$RUN" "$ROMS/ppu-shades.gba" --frames 30 --save-dir "$T/saves" --ppm "$T/src.ppm" \
         --scaled "$T/$mode.ppm" --scale $mode --quiet >/dev/null
  r=$(python3 host/check_scale.py "$T/src.ppm" "$T/$mode.ppm" $mode) && ok "scale $r" || bad "scale $r"
done

# 6. Frame skip: with --frameskip 1 only every other frame is rendered.
r=$("$RUN" "$ROMS/arm-arm.gba" --frames 120 --frameskip 1 --save-dir "$T/saves" --quiet | awk '/^frames/{print $4}')
[ "$r" -ge 55 ] && [ "$r" -le 65 ] && ok "frameskip 1 renders $r of 120 frames" || bad "frameskip 1 rendered $r of 120"

# 7. Frontend-decided skipping (the camera app's mode): skipping odd frames renders half.
r=$("$RUN" "$ROMS/arm-arm.gba" --frames 120 --frameskip -1 --save-dir "$T/saves" --quiet | awk '/^frames/{print $4}')
[ "$r" = 60 ] && ok "frontend-decided skip renders $r of 120 frames" || bad "frontend-decided skip rendered $r of 120"

# 8. A failed load releases the core (on the camera every retry leaked 42 MB before):
#    loading a missing file, then a real game, still gives the fresh-start picture.
r=$("$RUN" /nonexistent.gba --frames 600 --save-dir "$T/saves" --then roms/games/ucity-advance-v1.0.1.gba 2>&1)
fresh=$("$RUN" roms/games/ucity-advance-v1.0.1.gba --frames 600 --save-dir "$T/saves" --quiet | awk '/^final hash/{print $3}')
echo "$r" | grep -q "core refused" && ok "missing ROM is refused" || bad "missing ROM not refused"
[ "$(echo "$r" | awk '/^then final hash/{print $4}')" = "$fresh" ] && ok "game after a failed load = fresh start" \
  || bad "game after a failed load differs from a fresh start"

# 9. Switching games in one process (unload, deinit, init, load) gives the same picture
#    as a fresh start of the second game.
fresh=$("$RUN" roms/games/ucity-advance-v1.0.1.gba --frames 600 --save-dir "$T/saves" --quiet | awk '/^final hash/{print $3}')
switched=$("$RUN" roms/games/voxelburg_jam.gba --frames 600 --save-dir "$T/saves" --then roms/games/ucity-advance-v1.0.1.gba --quiet | awk '/^then final hash/{print $4}')
[ -n "$fresh" ] && [ "$fresh" = "$switched" ] && ok "game switch in one process = fresh start" || bad "game switch gave $switched, fresh start $fresh"

# 10. No state survives a game switch: every ROM without a key script, run after the ARM
#     test in the same process, shows its fresh-start picture. (gpSP kept its converted
#     palette across loads; patches/gpsp/0001-reset-converted-palette.patch.)
leaks=0
while read -r rom frames keys want _; do
  case "$rom" in ''|'#'*) continue;; esac
  [ "$keys" = - ] || continue
  got=$("$RUN" "$ROMS/arm-arm.gba" --frames 300 --save-dir "$T/saves" --then "$rom" --quiet | awk '/^then final hash/{print $4}')
  # --then runs the second game for the first game's frame count (300); compare with a
  # fresh 300-frame run of it.
  fresh=$("$RUN" "$rom" --frames 300 --save-dir "$T/saves" --quiet | awk '/^final hash/{print $3}')
  [ "$got" = "$fresh" ] || { bad "state leaks into $(basename "$rom") after another game"; leaks=1; }
done < "$EXPECTED"
[ $leaks = 0 ] && ok "no state leaks between games in one process"

echo
[ $fail = 0 ] && echo "all host tests passed" || echo "SOME HOST TESTS FAILED"
exit $fail
