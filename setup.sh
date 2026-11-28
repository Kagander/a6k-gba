#!/usr/bin/env bash
# One-time setup on macOS. Everything goes into ./toolchain (ignored by Git).
# Downloads about 940 MB: NDK r16b 840 MB (3 GB unpacked), build-tools 30.0.3 52 MB,
# android.jar (API 28) 47 MB, and a Sony-PMCA-RE clone.
# The NDK and build-tools are x86_64 binaries and run under Rosetta on Apple Silicon.
set -euo pipefail
cd "$(dirname "$0")"

TC="$PWD/toolchain"
EMU="${A6K_EMULATOR:-$HOME/Documents/a6k-emulator}"
mkdir -p "$TC"

fetch() { # url outfile sha1 (empty = no check)
  if [ ! -f "$2" ]; then
    echo ">> downloading $1"
    curl -fL --progress-bar -o "$2.part" "$1"
    mv "$2.part" "$2"
  fi
  if [ -n "${3:-}" ]; then
    echo "$3  $2" | shasum -a 1 -c - >/dev/null || { echo "ERROR: checksum mismatch for $2"; rm -f "$2"; exit 1; }
  fi
}

# 1. NDK r16b: the last NDK with GCC 4.9, which builds binaries that run on Android 2.3.7.
if [ ! -d "$TC/android-ndk-r16b" ]; then
  fetch https://dl.google.com/android/repository/android-ndk-r16b-darwin-x86_64.zip \
        "$TC/ndk.zip" e51e615449b98c716cf912057e2682e75d55e2de
  echo ">> unpacking NDK"
  unzip -q "$TC/ndk.zip" -d "$TC"
  rm -f "$TC/ndk.zip"
fi

# 2. SDK build-tools 30.0.3: aapt, d8, zipalign, apksigner.
if [ ! -d "$TC/build-tools" ]; then
  fetch https://dl.google.com/android/repository/f6d24b187cc6bd534c6c37604205171784ac5621.build-tools_r30.0.3-macosx.zip \
        "$TC/bt.zip" 0807cd3f0dbc33c8be7f3d6faa263f6b14b502b7
  rm -rf "$TC/bt-tmp"
  unzip -q "$TC/bt.zip" -d "$TC/bt-tmp"
  mv "$TC"/bt-tmp/* "$TC/build-tools"
  rmdir "$TC/bt-tmp"; rm -f "$TC/bt.zip"
fi

# 3. android.jar (API 28) to compile against. The app itself targets API 10.
mkdir -p "$TC/platform"
fetch https://raw.githubusercontent.com/Sable/android-platforms/master/android-28/android.jar \
      "$TC/platform/android.jar"

# 4. Sony-PMCA-RE with the emulator's socket backend (installs into the emulator without USB).
if [ ! -d "$TC/Sony-PMCA-RE" ]; then
  git clone -q https://github.com/ma1co/Sony-PMCA-RE.git "$TC/Sony-PMCA-RE"
  if [ -d "$EMU/a6000-qemu/tools/pmca-socket" ]; then
    ( cd "$TC/Sony-PMCA-RE"
      git checkout -q a82f5ba 2>/dev/null || echo "WARN: a82f5ba not found, patching HEAD"
      cp "$EMU/a6000-qemu/tools/pmca-socket/socket.py" pmca/usb/driver/generic/socket.py
      patch -s -p1 < "$EMU/a6000-qemu/tools/pmca-socket/sony-pmca-re-socket.patch" )
  else
    echo "WARN: $EMU not found; Sony-PMCA-RE has no socket backend (set A6K_EMULATOR)"
  fi
fi
if [ ! -d "$TC/venv" ]; then
  python3 -m venv "$TC/venv"
  "$TC/venv/bin/pip" -q install --upgrade pip
  "$TC/venv/bin/pip" -q install pyusb pycryptodomex tlslite-ng pyyaml asn1crypto certifi axmlparserpy==0.0.4
fi

# 5. The GBA core: libretro gpSP (GPL-2.0), pinned. Built from source by build.sh and host/Makefile.
GPSP_REV=5819380c2ffb0900219d700a382ee68c464ebb99
if [ ! -d jni/core/gpsp ]; then
  git clone -q https://github.com/libretro/gpsp.git jni/core/gpsp
fi
( cd jni/core/gpsp && git fetch -q origin "$GPSP_REV" 2>/dev/null; git checkout -q "$GPSP_REV" )
# Our fixes to the core live in patches/gpsp/ and are applied here, never edited in place.
for p in patches/gpsp/*.patch; do
  [ -f "$p" ] || continue
  if ( cd jni/core/gpsp && git apply --reverse --check "../../../$p" 2>/dev/null ); then
    continue                                   # already applied
  fi
  ( cd jni/core/gpsp && git apply "../../../$p" ) || { echo "ERROR: $p does not apply"; exit 1; }
  echo "applied $p"
done

echo "Setup done."
