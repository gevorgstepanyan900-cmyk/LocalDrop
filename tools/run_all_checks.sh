#!/usr/bin/env bash
# Everything that can be checked on a plain Linux machine (also used by the GitHub workflow):
#   1. C++ tests (unit tests, TCP transfers, shared vectors) - normal build and with AddressSanitizer
#   2. Kotlin tests (JUnit) - protocol rules, shared vectors, TCP transfers
#   3. Windows (C++) <-> Android (Kotlin) transfers over real TCP, both directions
#   4. static check of the Android resources and manifest
# Needs: g++, cmake, kotlinc (KOTLINC=/path/to/kotlinc/bin), java, junit4 (/usr/share/java/junit4.jar)
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
KOTLINC="${KOTLINC:-$(command -v kotlinc || true)}"
[ -z "$KOTLINC" ] && { echo "kotlinc not found (set KOTLINC)"; exit 2; }
KLIB="$(dirname "$(readlink -f "$KOTLINC")")/../lib"
JUNIT="${JUNIT:-/usr/share/java/junit4.jar:/usr/share/java/hamcrest-core.jar}"
export LC_ALL=C.UTF-8
B="$ROOT/build"; mkdir -p "$B"
rc=0
step() { echo; echo "================ $1"; }

step "1. C++ tests"
cmake -S "$ROOT/windows" -B "$B/cpp" -DCMAKE_BUILD_TYPE=Release >/dev/null && cmake --build "$B/cpp" -j4 2>&1 | grep -E "error|warning"
(cd "$ROOT/windows" && "$B/cpp/ld_tests" | grep -E "FAIL|passed") || true
(cd "$ROOT/windows" && "$B/cpp/ld_tests" >/dev/null) || rc=1
g++ -std=c++17 -O1 -g -fsanitize=address,undefined -pthread "$ROOT"/windows/src/ld_{core,fs,net,settings}.cpp "$ROOT/windows/tests/test_main.cpp" -o "$B/ld_tests_asan" \
  && (cd "$ROOT/windows" && "$B/ld_tests_asan" | grep -E "FAIL|ERROR|runtime error|passed") ; (cd "$ROOT/windows" && "$B/ld_tests_asan" >/dev/null 2>&1) || rc=1

step "2. Kotlin tests (JUnit)"
K="$ROOT/android/app/src"
"$KOTLINC" -nowarn -jvm-target 1.8 -cp "$JUNIT" "$K"/main/java/com/localdrop/app/{Protocol,Engine,Tree,Net,Pull}.kt "$K"/test/java/com/localdrop/app/*.kt -d "$B/kotlin" 2>&1 | grep -v "^$\|Picked up"
(cd "$ROOT/android/app" && java -Dld.vectors="$ROOT/testvectors" -cp "$B/kotlin:$JUNIT:$KLIB/kotlin-stdlib.jar" org.junit.runner.JUnitCore com.localdrop.app.ProtocolTest com.localdrop.app.TransferTest com.localdrop.app.PullBrokerTest 2>&1 | grep -E "^OK|FAIL|Tests run|^[0-9]+\)" ) || rc=1

step "3. Windows(C++) <-> Android(Kotlin) over TCP"
cp "$B/cpp/ld_cli" "$B/ld_cli"
"$ROOT/tools/interop_test.sh" "$B/ld_cli" "$B/kotlin" "$KLIB/kotlin-stdlib.jar" 2>&1 | grep -v "Picked up" || rc=1

step "4. Windows texts (3 languages) are in sync with the generated header"
H="$ROOT/windows/src/strings_win.h"; before="$(md5sum "$H" | cut -d' ' -f1)"
python3 "$ROOT/tools/windows_strings.py" && after="$(md5sum "$H" | cut -d' ' -f1)"
if [ "$before" = "$after" ]; then echo "PASS  strings_win.h is up to date (placeholders agree in English / Armenian / Russian)"; else echo "FAIL  strings_win.h was out of date (now regenerated)"; rc=1; fi

step "5. Android resources and manifest"
python3 "$ROOT/tools/validate_android.py" "$ROOT/android" || rc=1

echo; [ $rc -eq 0 ] && echo "=== ALL CHECKS PASSED ===" || echo "=== SOME CHECKS FAILED ==="
exit $rc
