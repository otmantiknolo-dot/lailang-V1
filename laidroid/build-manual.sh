#!/usr/bin/env bash
# Manual APK build (no Gradle daemon): cmake/NDK + aapt2 + kotlinc + d8 + apksigner.
# Used because Gradle's daemon needs localhost TCP which some sandboxes block.
set -euo pipefail
cd "$(dirname "$0")"
TC="$HOME/workspace/toolchains"
export JAVA_HOME="$TC/jdk17"
export ANDROID_HOME="$TC/android-sdk"
export PATH="$JAVA_HOME/bin:$PATH"
BT="$ANDROID_HOME/build-tools/34.0.0"
NDK="$ANDROID_HOME/ndk/26.3.11579264"
CMAKE="$ANDROID_HOME/cmake/3.22.1/bin/cmake"
OUT="$PWD/build-manual"
mkdir -p "$OUT"/{res,classes,dex,apk/lib/arm64-v8a,apk/lib/armeabi-v7a}

echo "== native engine (arm64-v8a + armeabi-v7a) =="
for ABI in arm64-v8a armeabi-v7a; do
  if [ -f "$OUT/apk/lib/$ABI/liblailang.so" ]; then echo "native $ABI cached"; continue; fi
  "$CMAKE" -S app/src/main/cpp -B "$OUT/native-$ABI" \
    -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
    -DANDROID_ABI="$ABI" -DANDROID_PLATFORM=android-24 \
    -DANDROID_STL=c++_shared -DCMAKE_BUILD_TYPE=Release >/dev/null
  "$CMAKE" --build "$OUT/native-$ABI" -j"$(nproc)" 2>&1 | tail -2
  cp "$OUT/native-$ABI/liblailang.so" "$OUT/apk/lib/$ABI/"
  cp "$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/lib/$([ $ABI = arm64-v8a ] && echo aarch64-linux-android || echo arm-linux-androideabi)/libc++_shared.so" "$OUT/apk/lib/$ABI/"
done

echo "== resources =="
"$BT/aapt2" compile --dir app/src/main/res -o "$OUT/res.zip"
"$BT/aapt2" link -o "$OUT/base.apk" -I "$ANDROID_HOME/platforms/android-34/android.jar" \
  --manifest app/src/main/AndroidManifest.xml -A app/src/main/assets \
  --min-sdk-version 24 --target-sdk-version 34 --version-code 50 --version-name 5.0 \
  "$OUT/res.zip"

echo "== kotlin =="
"$TC/kotlinc/bin/kotlinc" -classpath "$ANDROID_HOME/platforms/android-34/android.jar" \
  -d "$OUT/classes" app/src/main/java/com/lailang/laidroid/*.kt
# kotlin stdlib runtime classes
cd "$OUT/classes" && jar xf "$TC/kotlinc/lib/kotlin-stdlib.jar" && cd - >/dev/null
(cd "$OUT/classes" && "$JAVA_HOME/bin/jar" cf "$OUT/classes.jar" .)
"$BT/d8" --lib "$ANDROID_HOME/platforms/android-34/android.jar" --min-api 24 \
  --output "$OUT/dex" "$OUT/classes.jar"

echo "== package =="
cd "$OUT/apk" && cp ../base.apk app.apk && cp ../dex/classes.dex . \
  && zip -q -r app.apk classes.dex lib && cd - >/dev/null
"$BT/zipalign" -f 4 "$OUT/apk/app.apk" "$OUT/aligned.apk"
if [ ! -f "$OUT/debug.keystore" ]; then
  "$JAVA_HOME/bin/keytool" -genkeypair -keystore "$OUT/debug.keystore" -storepass android \
    -alias androiddebugkey -keypass android -keyalg RSA -keysize 2048 -validity 10000 \
    -dname "CN=Android Debug,O=Laidroid,C=MA" >/dev/null 2>&1
fi
"$BT/apksigner" sign --ks "$OUT/debug.keystore" --ks-pass pass:android \
  --out "$HOME/workspace/lailang/Laidroid-5.0-debug.apk" "$OUT/aligned.apk"
echo "APK: $HOME/workspace/lailang/Laidroid-5.0-debug.apk"
ls -lh "$HOME/workspace/lailang/Laidroid-5.0-debug.apk"
