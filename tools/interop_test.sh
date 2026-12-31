#!/usr/bin/env bash
# Windows host (C++) <-> Android client (Kotlin) over real TCP/UDP on this machine.
#   tools/interop_test.sh <host_sim binary> <compiled Kotlin classes> <kotlin-stdlib.jar>
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SIM="${1:-$ROOT/build/host_sim}"
KCLS="${2:-$ROOT/build/kotlin}"
STD="${3:-$(dirname "$(readlink -f "$(command -v kotlinc)")")/../lib/kotlin-stdlib.jar}"
export LC_ALL=C.UTF-8
JAVA="java -cp $KCLS:$STD com.localdesk.app.Interop"
W="$(mktemp -d)"; trap 'rm -rf "$W"; kill $(jobs -p) 2>/dev/null' EXIT
fail=0
ok() { echo "PASS  $1"; }
bad() { echo "FAIL  $1"; fail=$((fail+1)); }
wait_listening() { for i in $(seq 1 100); do grep -q LISTENING "$1" 2>/dev/null && return 0; sleep 0.1; done; return 1; }

EXPECT_EVENTS=$'EVENT abs 10 20\nEVENT btn 0 down\nEVENT btn 0 up\nEVENT wheel 0 -120\nEVENT key 65 30 down\nEVENT key 37 75 up ext\nEVENT text 0041 0431 d83d de00 \nEVENT keychar 99 1\nEVENT abs 965 7\nEVENT release'

# ---- 1. login with the PIN, the picture becomes exactly the screen (two monitors), input arrives
"$SIM" 48201 135790 48301 "$W/pairs.txt" > "$W/host1.txt" 2>&1 & P=$!
wait_listening "$W/host1.txt" || bad "simulated PC did not start"
CRC0=$(grep "FINAL_CRC 0" "$W/host1.txt" | awk '{print $3}'); CRC1=$(grep "FINAL_CRC 1" "$W/host1.txt" | awk '{print $3}')
$JAVA client 127.0.0.1 48201 135790 pin "$CRC0" "$CRC1" "$W/pairkey.txt" > "$W/client1.txt" 2>&1; C=$?; wait $P
if [ $C -eq 0 ] && grep -q "PICTURE0 exact" "$W/client1.txt" && grep -q "PICTURE1 exact" "$W/client1.txt"; then ok "Kotlin client <-> C++ host: encrypted login, the screen arrives and becomes EXACTLY the host's screen (both monitors)"; else bad "picture"; cat "$W/client1.txt"; fi
JR=$(grep JPEG_RECTS "$W/client1.txt" | awk '{print $2}')
if [ "${JR:-0}" -gt 0 ]; then ok "JPEG rectangles of the C++ encoder were decoded by the Kotlin side ($JR rectangles)"; else bad "no JPEG rectangles were exercised"; fi
GOT=$(grep "^EVENT" "$W/host1.txt")
if [ "$GOT" == "$EXPECT_EVENTS" ]; then ok "mouse, buttons, wheel, keys, Unicode text and Ctrl+C from Kotlin reach the host in the right order (and everything is released at the end)"; else bad "input events"; echo "$GOT"; fi

# ---- 2. wrong PIN
"$SIM" 48202 135790 > "$W/host2.txt" 2>&1 & P=$!
wait_listening "$W/host2.txt"
$JAVA client 127.0.0.1 48202 000000 pin 0 0 > "$W/client2.txt" 2>&1; C=$?; wait $P
if [ $C -ne 0 ] && grep -q "LOGIN_FAILED 1" "$W/client2.txt" && grep -q "login failed" "$W/host2.txt"; then ok "a wrong PIN is refused by the C++ host with the reason, no picture is sent"; else bad "wrong pin"; cat "$W/client2.txt"; fi

# ---- 3. the remembered phone logs in without the PIN
KEY=$(cat "$W/pairkey.txt")
"$SIM" 48203 999999 48303 "$W/pairs.txt" > "$W/host3.txt" 2>&1 & P=$!
wait_listening "$W/host3.txt"
$JAVA client 127.0.0.1 48203 "$KEY" paired "$CRC0" "$CRC1" > "$W/client3.txt" 2>&1; C=$?; wait $P
if [ $C -eq 0 ] && grep -q "PICTURE0 exact" "$W/client3.txt"; then ok "a remembered phone logs in with its key, not the PIN (and the PIN of the host had even changed)"; else bad "paired login"; cat "$W/client3.txt"; fi

# ---- 4. discovery: the PC answers the phone's query directly
"$SIM" 48204 111111 48304 > "$W/host4.txt" 2>&1 & P=$!
wait_listening "$W/host4.txt"
$JAVA discover 48404 48304 > "$W/client4.txt" 2>&1; C=$?
kill $P 2>/dev/null; wait $P 2>/dev/null
if [ $C -eq 0 ]; then ok "discovery: the phone finds the PC (query -> direct answer): $(grep FOUND "$W/client4.txt")"; else bad "discovery"; cat "$W/client4.txt"; fi

# ---- 5. the PC does not accept the phone's connection (nothing listens on that port): the PC connects to the phone
"$SIM" 48205 135790 48305 > "$W/host5.txt" 2>&1 & P=$!
wait_listening "$W/host5.txt"
java -Ddk.dport=48305 -cp "$KCLS:$STD" com.localdesk.app.Interop client 127.0.0.1 48999 135790 pin "$CRC0" "$CRC1" > "$W/client5.txt" 2>&1; C=$?; wait $P
if [ $C -eq 0 ] && grep -q CONNECTED_BACK "$W/host5.txt" && grep -q "PICTURE0 exact" "$W/client5.txt" && [ "$(grep '^EVENT' "$W/host5.txt")" == "$EXPECT_EVENTS" ]; then ok "blocked incoming connection: the PC connects back to the phone, then picture and input work the same"; else bad "connect back"; cat "$W/client5.txt" "$W/host5.txt"; fi

# ---- 6. nothing from the phone reaches the PC: the PC finds the phone and calls it
DK_CALL=127.0.0.1:48406 "$SIM" 48206 135790 > "$W/host6.txt" 2>&1 & P=$!
$JAVA listen 48406 135790 "$CRC0" "$CRC1" > "$W/client6.txt" 2>&1; C=$?; wait $P
if [ $C -eq 0 ] && grep -q "PHONE Kotlin phone" "$W/host6.txt" && grep -q "PICTURE0 exact" "$W/client6.txt" && [ "$(grep '^EVENT' "$W/host6.txt")" == "$EXPECT_EVENTS" ]; then ok "the PC finds the phone and calls it; login, picture and input work on that connection"; else bad "PC calls phone"; cat "$W/client6.txt" "$W/host6.txt"; fi

# ---- 7. "second screen" chosen on the phone: only the second screen is shown, a tap lands there
"$SIM" 48207 135790 > "$W/host7.txt" 2>&1 & P=$!
wait_listening "$W/host7.txt"
$JAVA second 127.0.0.1 48207 135790 "$CRC1" > "$W/client7.txt" 2>&1; C=$?; wait $P
EXPECT2=$'EVENT abs 965 7\nEVENT abs 965 7\nEVENT btn 0 down\nEVENT btn 0 up\nEVENT release'
if [ $C -eq 0 ] && [ "$(grep '^EVENT' "$W/host7.txt")" == "$EXPECT2" ]; then ok "second-screen mode: the phone gets only the second screen and a tap happens there"; else bad "second mode"; cat "$W/client7.txt" "$W/host7.txt"; fi

# ---- 8. the phone shows its own screen on the PC
"$SIM" 48208 135790 > "$W/host8.txt" 2>&1 & P=$!
wait_listening "$W/host8.txt"
$JAVA mirror 127.0.0.1 48208 135790 > "$W/client8.txt" 2>&1; C=$?; wait $P
if [ $C -eq 0 ] && grep -q "PHONE_FRAME 720x1600 left red right blue" "$W/host8.txt" && ! grep -q "^EVENT [abw]" "$W/host8.txt"; then ok "mirror mode: the phone's picture arrives at the PC with the right colours and is acknowledged"; else bad "mirror"; cat "$W/client8.txt" "$W/host8.txt"; fi

echo; [ $fail -eq 0 ] && echo "ALL INTEROP CHECKS PASSED" || echo "FAILURES: $fail"
exit $fail
