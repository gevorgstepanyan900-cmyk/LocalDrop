# LocalDesk protocol v1 (all integers big-endian)

## Discovery (UDP 47813)
Host → broadcast every 2 s: `LDSK1|<hostId 32 hex>|<tcpPort>|W|<name>`.
Phone → broadcast `LDSKQ|<clientId>`; the host answers the sender directly with the same text as `LDSK1R|...`.

## Connect back
If the phone's TCP connection fails (2.5 s), it listens on a random port and sends `LDSKP|<clientId>|<port>|<token 32 hex>`
by UDP to the PC (47813). The PC connects to the sender's address, writes `"LDSP" || token`, and both continue below
exactly as on a normal connection (the phone still sends HELLO first).

## The PC calls the phone (TCP 47815 on the phone)
Used when nothing from the phone reaches the PC. Phones become known to the PC by their `LDSKQ|<clientId>|<port>|<name>`
questions, their `LDSKH|...` direct answers to announcements, or a search: the PC connects to every address of its /24 and
sends `"LDSI"`, the phone answers `LDSK-PHONE|<clientId>|<name>\n`. To invite, the PC connects and sends
`"LDSC" | hostId 32 hex | nameLength u8 | name`, then waits (90 s) for the phone's HELLO on that same connection.
A connect-back request may end with `|<hostId>`; only that PC answers it.

## Connection (TCP 47814)
1. Plain handshake, each message `type u8 | len u32 | payload`:
   HELLO(1) phone→PC and HELLO_ACK(2) PC→phone: `"LDSK" | version u8 | id 16 | name str | X25519 public 32 | nonce 16`.
2. `shared = X25519(...)`, `transcript = SHA-256(hello || ack)`, `prk = HKDF-Extract(salt=transcript, shared)`;
   `HKDF-Expand(prk, "LDSK c2h key"/"LDSK h2c key", 32)` and `"LDSK c2h iv"/"LDSK h2c iv", 12`.
3. Every record after that: `len u32 | AES-256-GCM(type u8 | payload) | tag 16`; nonce = iv XOR record counter; AAD = len.
   `str` = `u16 length | UTF-8`.

## Login
Phone: `AUTH(0x20) = mode u8 (0 PIN, 1 paired) | HMAC-SHA256(secret, "LDSK-auth" || transcript || clientId) 32 | wantPair u8`.
PC: `AUTH_OK(0x01) = pairKey 32 | hostName str` (pairKey meaningful only for a PIN login with wantPair) or
`AUTH_FAIL(0x02) = reason u8 (1 bad PIN, 2 locked, 3 unknown device, 4 busy - reserved) | retryAfterSeconds u16`.
One session at a time: a new successful login ends the previous one.
Three wrong tries from one address lock it (1, 2, 4 … 15 min); 12 wrong PINs from all addresses in 10 min lock PIN logins for 5 min.

## PC → phone
- `SCREEN_INFO(0x12) = selected u8 | count u8 | count × (x i32, y i32, w i32, h i32, primary u8) | streamW u16 | streamH u16 | scale u8`
- `FRAME(0x10) = frameId u32 | w u16 | h u16 | flags u8 | count u16 | count × (x u16, y u16, w u16, h u16, enc u8, len u32, data)`
  enc: 0 solid (one BGRA pixel), 1 LZ4 of BGRA, 2 JPEG, 3 raw BGRA. 32×32 tiles; lossy tiles are resent losslessly once still.
- `CURSOR(0x11) = x i32 | y i32 | shape u8 | visible u8` (stream coordinates); `PONG(0x13)` echoes the ping.

## Phone → PC
`ACK(0x21) frameId u32` (at most 2 frames are in flight) · `MOUSE_ABS(0x30) x i32, y i32` (stream coordinates) ·
`MOUSE_BTN(0x31) button u8 (0 L,1 R,2 M), down u8` · `WHEEL(0x32) dx i16, dy i16` (120 = one notch) ·
`KEY(0x33) vk u16, scan u16, flags u8 (1 up, 2 extended)` · `TEXT(0x34) str` · `KEYCHAR(0x35) codepoint u32, mods u8 (1 Ctrl,2 Alt,4 Shift,8 Win)` ·
`RELEASE_ALL(0x36)` · `SET_QUALITY(0x40) jpeg u8, fps u8, half u8` · `SELECT_MONITOR(0x41) index u8` · `REQUEST_FULL(0x42)` · `PING(0x43)` · `EXTEND(0x44)` (the host plugs in its built-in virtual screen when there is no second one, then Windows "Extend"; SCREEN_INFO follows).
While the phone views a screen that is not the main one, the host moves windows caused by its input there.

## Modes (phone → PC, right after login)
`MODE(0x45) u8`: 1 main screen, 2 second screen, 3 mirror. A host that hears nothing for 1.5 s uses 1.
In mode 2 the host sends no picture and accepts no input until a non-main screen is selected (it may add its virtual
one); pointer, clicks and keys stay on it. If there is none, or it disappears: `MODE_FAIL(0x14) u8` (1 none, 2 gone),
then nothing more until a new MODE. In mode 3 the phone sends `PHONE_FRAME(0x50) id u32, w u16, h u16, JPEG`, the PC
answers `PHONE_ACK(0x15) id u32`; the phone keeps at most 2 unacknowledged.
