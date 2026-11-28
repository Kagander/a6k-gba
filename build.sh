#!/usr/bin/env bash
# Builds A6KGBA.apk. Run ./setup.sh once first.
# Stages as in DoomCam: ndk-build, aapt, javac, d8, repackage, zipalign + apksigner (v1 only).
set -euo pipefail
cd "$(dirname "$0")"

TC="$PWD/toolchain"
NDK="${ANDROID_NDK:-$TC/android-ndk-r16b}"
BT="${BUILD_TOOLS:-$TC/build-tools}"
JAR="${PLATFORM_JAR:-$TC/platform/android.jar}"
MINSDK=9
OUT=A6KGBA.apk

[ -x "$NDK/ndk-build" ] || { echo "ERROR: NDK not found at $NDK; run ./setup.sh"; exit 1; }
[ -x "$BT/aapt" ] || { echo "ERROR: build-tools not found at $BT; run ./setup.sh"; exit 1; }
command -v javac >/dev/null || { echo "ERROR: no javac"; exit 1; }

rm -rf build && mkdir -p build/gen build/classes build/dex build/apk

echo "== 1/6 native (ndk-build) =="
# r16b only knows x86_64 hosts; under an x86_64 shell (Rosetta) uname -m says x86_64.
NDKBUILD=("$NDK/ndk-build")
[ "$(uname -m)" = arm64 ] && NDKBUILD=(arch -x86_64 /bin/bash "$NDK/ndk-build")
"${NDKBUILD[@]}" -s NDK_PROJECT_PATH=. NDK_APPLICATION_MK=jni/Application.mk \
                 NDK_LIBS_OUT=build/libs NDK_OUT=build/obj -j"$(sysctl -n hw.ncpu)"

echo "== 2/6 resources (aapt) =="
mkdir -p assets
"$BT/aapt" package -f -m -M AndroidManifest.xml -S res -A assets -I "$JAR" \
  -J build/gen -F build/app.ap_

echo "== 3/6 java (javac) =="
find src build/gen -name '*.java' > build/sources.txt
javac -nowarn -Xlint:-options -encoding UTF-8 -source 1.8 -target 1.8 \
      -bootclasspath "$JAR" -classpath "$JAR" -d build/classes @build/sources.txt

# d8 2.1.7 crashes with a bare NullPointerException on MethodParameters entries without a
# name, which javac 21 writes for inner, anonymous and local classes and for bridge
# methods (generic interfaces). Say which class it is instead.
bad=$(for c in $(find build/classes -name '*.class'); do
        if javap -v "$c" 2>/dev/null | grep -q MethodParameters; then echo "$c"; fi; done)
if [ -n "$bad" ]; then
  echo "ERROR: these classes have MethodParameters, which d8 2.1.7 cannot dex:"
  echo "$bad"
  echo "Use static nested or top-level classes, and raw types instead of generic interfaces."
  exit 1
fi

echo "== 4/6 dex (d8) =="
find build/classes -name '*.class' > build/classes.txt
java -cp "$BT/lib/d8.jar" com.android.tools.r8.D8 \
     --min-api "$MINSDK" --lib "$JAR" --output build/dex @build/classes.txt

echo "== 5/6 package =="
cp build/app.ap_ build/unsigned.apk
cp build/dex/classes.dex build/apk/
mkdir -p build/apk/lib
cp -R build/libs/armeabi-v7a build/apk/lib/
( cd build/apk && "$BT/aapt" add -f ../unsigned.apk classes.dex lib/armeabi-v7a/*.so >/dev/null )

echo "== 6/6 align + sign =="
[ -f debug.keystore ] || keytool -genkeypair -keystore debug.keystore \
  -storepass android -keypass android -alias a6kgba -keyalg RSA -keysize 2048 \
  -validity 10000 -dname "CN=A6K GBA, O=Local" 2>/dev/null
"$BT/zipalign" -f -p 4 build/unsigned.apk build/aligned.apk
# v1 signing only, with min-sdk 9 so apksigner uses SHA-1 digests: Android 2.3 cannot
# verify SHA-256 JAR signatures and the camera refuses the app without a useful message.
"$BT/apksigner" sign --ks debug.keystore --ks-pass pass:android --key-pass pass:android \
  --min-sdk-version "$MINSDK" --max-sdk-version 30 \
  --v1-signing-enabled true --v2-signing-enabled false --v3-signing-enabled false \
  --out "$OUT" build/aligned.apk

echo "Built: $PWD/$OUT"
