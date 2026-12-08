#!/usr/bin/env bash
# Windows engine (C++) <-> Android engine (Kotlin): real TCP transfers in both directions on this machine.
# Needs: g++ (or an existing ld_cli), kotlinc, java, junit4 (only for the unit tests, not here).
#   tools/interop_test.sh [path/to/ld_cli] [directory with the compiled Kotlin classes] [kotlin-stdlib.jar]
set -u
export LC_ALL=C.UTF-8   # file names with Armenian letters must be treated as UTF-8 by Java
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
CLI="${1:-$ROOT/build/ld_cli}"
KCLS="${2:-$ROOT/build/kotlin}"
STD="${3:-$(dirname "$(readlink -f "$(command -v kotlinc)")")/../lib/kotlin-stdlib.jar}"
JAVA="java -cp $KCLS:$STD com.localdrop.app.Interop"
W="$(mktemp -d)"; trap 'rm -rf "$W"' EXIT
fail=0
ok() { echo "PASS  $1"; }
bad() { echo "FAIL  $1"; fail=$((fail+1)); }

# ---- test data: folder with Unicode names, empty file, empty folder, 24 MB file
mkdir -p "$W/src/Album/sub/deep" "$W/src/Album/emptydir"
head -c 3000017 /dev/urandom > "$W/src/Album/sub/deep/b.bin"
printf 'x' > "$W/src/Album/x.txt"
ARM=$'\xd5\xa2\xd5\xa1\xd6\x80\xd5\xa5\xd6\x82 \xd5\xb6\xd5\xaf\xd5\xa1\xd6\x80.txt'   # a real Armenian file name (UTF-8)
printf 'unicode' > "$W/src/Album/$ARM"
: > "$W/src/empty.txt"
printf 'hello' > "$W/src/small.txt"
head -c 25165829 /dev/urandom > "$W/src/big.bin"
ITEMS=("$W/src/Album" "$W/src/empty.txt" "$W/src/small.txt" "$W/src/big.bin")

compare() {  # $1 = destination folder; prints what differs
  local d="$1" okk=0
  diff -r "$W/src/Album" "$d/Album" >/dev/null 2>&1 || { echo "  differs: Album folder"; diff -r "$W/src/Album" "$d/Album" 2>&1 | head -3; okk=1; }
  cmp -s "$W/src/big.bin" "$d/big.bin" || { echo "  differs: big.bin"; okk=1; }
  cmp -s "$W/src/small.txt" "$d/small.txt" || { echo "  differs: small.txt"; okk=1; }
  { [ -f "$d/empty.txt" ] && [ ! -s "$d/empty.txt" ]; } || { echo "  missing: empty.txt"; okk=1; }
  [ -d "$d/Album/emptydir" ] || { echo "  missing: Album/emptydir"; okk=1; }
  return $okk
}
wait_listening() { for i in $(seq 1 100); do grep -q LISTENING "$1" 2>/dev/null && return 0; sleep 0.1; done; return 1; }

# ---- 1. Kotlin (Android) sends -> C++ (Windows) receives
mkdir -p "$W/d1"; "$CLI" recv 48101 "$W/d1" > "$W/r1.txt" 2>&1 & P=$!
wait_listening "$W/r1.txt" || bad "C++ receiver did not start"
$JAVA send 127.0.0.1 48101 "${ITEMS[@]}" > "$W/s1.txt" 2>&1; S=$?; wait $P; R=$?
if [ $S -eq 0 ] && [ $R -eq 0 ] && compare "$W/d1"; then ok "Android(Kotlin) -> Windows(C++): folder, empty file/folder, Unicode name, 25 MB file"; else bad "Kotlin -> C++"; cat "$W/s1.txt" "$W/r1.txt"; fi

# ---- 2. C++ (Windows) sends -> Kotlin (Android) receives
mkdir -p "$W/d2"; $JAVA recv 48102 "$W/d2" > "$W/r2.txt" 2>&1 & P=$!
wait_listening "$W/r2.txt" || bad "Kotlin receiver did not start"
"$CLI" send 127.0.0.1 48102 "${ITEMS[@]}" > "$W/s2.txt" 2>&1; S=$?; wait $P; R=$?
if [ $S -eq 0 ] && [ $R -eq 0 ] && compare "$W/d2"; then ok "Windows(C++) -> Android(Kotlin): the same content"; else bad "C++ -> Kotlin"; cat "$W/s2.txt" "$W/r2.txt"; fi

# ---- 3. declined on the other side (both directions)
mkdir -p "$W/d3"; "$CLI" recv 48103 "$W/d3" decline > "$W/r3.txt" 2>&1 & P=$!
wait_listening "$W/r3.txt"; $JAVA send 127.0.0.1 48103 "$W/src/small.txt" > "$W/s3.txt" 2>&1; wait $P
if grep -q "RESULT rejected\|RESULT REJECTED" "$W/s3.txt" && [ -z "$(ls -A "$W/d3")" ]; then ok "Kotlin sender is told 'declined' by the C++ receiver, nothing written"; else bad "decline (Kotlin -> C++)"; cat "$W/s3.txt"; fi
mkdir -p "$W/d4"; $JAVA recv 48104 "$W/d4" decline > "$W/r4.txt" 2>&1 & P=$!
wait_listening "$W/r4.txt"; "$CLI" send 127.0.0.1 48104 "$W/src/small.txt" > "$W/s4.txt" 2>&1; wait $P
if grep -q "RESULT rejected" "$W/s4.txt" && [ -z "$(ls -A "$W/d4")" ]; then ok "C++ sender is told 'declined' by the Kotlin receiver, nothing written"; else bad "decline (C++ -> Kotlin)"; cat "$W/s4.txt"; fi

# ---- 4. second transfer into the same folder: nothing is overwritten, both implementations name it the same way
mkdir -p "$W/d5"; for round in 1 2; do
  "$CLI" recv 4811$round "$W/d5" > "$W/r5.txt" 2>&1 & P=$!; wait_listening "$W/r5.txt"
  $JAVA send 127.0.0.1 4811$round "$W/src/small.txt" "$W/src/Album" > /dev/null 2>&1; wait $P
done
if [ -f "$W/d5/small.txt" ] && [ -f "$W/d5/small (1).txt" ] && [ -d "$W/d5/Album (1)" ]; then ok "repeated transfer: 'small (1).txt' and 'Album (1)'"; else bad "unique names"; ls "$W/d5"; fi

# ---- 5. "connect back": the sender (Android) cannot connect to the receiver (Windows), so the RECEIVER opens the connection
#         and sends M_PULL + token; the side that accepted it then sends the files
mkdir -p "$W/d6"; $JAVA send-pull 48120 00000000deadbeef "${ITEMS[@]}" > "$W/s6.txt" 2>&1 & P=$!
wait_listening "$W/s6.txt" || bad "Kotlin sender (pull) did not start"
"$CLI" pull 127.0.0.1 48120 00000000deadbeef "$W/d6" > "$W/r6.txt" 2>&1; R=$?; wait $P; S=$?
if [ $S -eq 0 ] && [ $R -eq 0 ] && compare "$W/d6"; then ok "connect back: Windows(C++) opens the connection, Android(Kotlin) sends - same content"; else bad "connect back (C++ pulls from Kotlin)"; cat "$W/s6.txt" "$W/r6.txt"; fi
mkdir -p "$W/d7"; $JAVA send-pull 48121 00000000deadbeef "$W/src/small.txt" > "$W/s7.txt" 2>&1 & P=$!
wait_listening "$W/s7.txt"; "$CLI" pull 127.0.0.1 48121 0000000000000001 "$W/d7" > "$W/r7.txt" 2>&1; wait $P
if grep -q "wrong token" "$W/s7.txt" && [ -z "$(ls -A "$W/d7")" ]; then ok "connect back with a wrong token: refused, nothing written"; else bad "wrong token"; cat "$W/s7.txt"; fi

echo; [ $fail -eq 0 ] && echo "ALL INTEROP CHECKS PASSED" || echo "FAILURES: $fail"
exit $fail
