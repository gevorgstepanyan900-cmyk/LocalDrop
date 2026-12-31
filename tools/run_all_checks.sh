#!/usr/bin/env bash
# Everything that can be checked without Windows and without a phone. Needs g++, cmake, a JDK, kotlinc, junit4;
# MinGW-w64 and NSIS to also build the installer; ANDROID_JAR=<platforms/android-34/android.jar> to compile-check the app.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
B="$ROOT/build"
export LC_ALL=C.UTF-8
KLIB="${KOTLIN_LIB:-$(dirname "$(readlink -f "$(command -v kotlinc)")")/../lib}"
JUNIT="${JUNIT_CP:-/usr/share/java/junit4.jar:/usr/share/java/hamcrest-core.jar}"
APP="$ROOT/android/app/src"

echo "== 1. C++ host: unit tests and complete sessions over TCP"
cmake -S "$ROOT/host" -B "$B/native" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$B/native" -j"$(nproc)" >/dev/null
(cd "$ROOT/host" && DK_VECTORS="$ROOT/testvectors" "$B/native/dk_tests" | tail -1)

echo "== 2. Android logic: crypto, decoder, gestures"
rm -rf "$B/kotlin"
kotlinc -nowarn -jvm-target 1.8 -cp "$JUNIT" \
  "$APP"/main/java/com/localdesk/app/{Crypto,Lz4,Protocol,Codec,RemoteClient,Discovery,Viewport,TouchController,KeyMap}.kt \
  "$APP"/test/java/com/localdesk/app/*.kt "$ROOT"/android/interop/Interop.kt -d "$B/kotlin"
(cd "$ROOT/android/app" && java -Ddk.vectors="$ROOT/testvectors" -cp "$B/kotlin:$JUNIT:$KLIB/kotlin-stdlib.jar" \
  org.junit.runner.JUnitCore com.localdesk.app.CryptoTest com.localdesk.app.CodecTest com.localdesk.app.TouchTest | tail -2)

echo "== 3. Windows host (C++) <-> Android client (Kotlin)"
"$ROOT/tools/interop_test.sh" "$B/native/host_sim" "$B/kotlin" "$KLIB/kotlin-stdlib.jar"

echo "== 4. Android resources and manifest"
python3 "$ROOT/tools/validate_android.py" "$ROOT/android"

if [ -n "${ANDROID_JAR:-}" ]; then
  echo "== 5. all Android sources against the Android API"
  python3 "$ROOT/tools/gen_r_stub.py" "$ROOT/android" "$B/R_stub.kt"
  rm -rf "$B/android-check"
  kotlinc -nowarn -jvm-target 1.8 -no-jdk -no-reflect -cp "$ANDROID_JAR:$JUNIT" "$B/R_stub.kt" \
    "$APP"/main/java/com/localdesk/app/*.kt "$APP"/test/java/com/localdesk/app/*.kt -d "$B/android-check"
  echo "compiles"
fi

if command -v i686-w64-mingw32-g++-posix >/dev/null && command -v x86_64-w64-mingw32-g++-posix >/dev/null && command -v makensis >/dev/null; then
  echo "== 6. Windows program and installer"
  "$ROOT/tools/build_windows.sh" | tail -1
fi
echo "ALL CHECKS PASSED"
