# LocalDrop wire protocol, version 1

Two TCP/UDP parts. Everything is local: no server, no internet, no accounts.

## 1. Discovery (UDP, port 47811)

Every device sends a broadcast packet about every 2 seconds (and a quick burst at start-up) to the broadcast
address of each of its Wi-Fi / Ethernet interfaces. One UTF-8 line, at most 200 bytes:

    LDRP1|<deviceId: 32 lower-case hex digits>|<tcpPort>|<platform: W, A or L>|<device name>

The name must not contain `|` or control characters (they are replaced by `_`) and is at most 64 bytes.
A device that has not been heard for 7 seconds is removed from the list. Packets with the own id are ignored.

**Direct reply.** A broadcast often reaches only one of the two devices (router or phone filtering of broadcast packets,
one-way firewall rules). So a device that receives an announcement also answers it with a *unicast* packet to the sender's
address and port, in the same format but with the first field `LDRP1R` instead of `LDRP1`. A reply is never answered
again (no storms), and a device answers the same sender at most once every 1.5 seconds. Older programs ignore `LDRP1R`.
(Fallback when broadcast is blocked by the router: type the IP address by hand, the TCP port is 47812.)

## 2. Transfer (TCP, default port 47812)

The device that wants to send connects to the receiver. Because every device is also a receiver, transfers
work in both directions. All integers are big-endian.

Control message:  `type:u8  length:u32  payload[length]`

| type | name       | payload |
|------|------------|---------|
| 1    | HELLO      | `"LDRP" version:u8(=1) deviceId[16] platform:u8 name:str` (sender -> receiver) |
| 2    | HELLO_ACK  | same layout (receiver -> sender) |
| 3    | OFFER      | `transferId:u64 count:u32 totalBytes:u64` then `count` x `kind:u8(0 file,1 dir) path:str size:u64 mtimeMs:i64` |
| 4    | ACCEPT     | `transferId:u64` |
| 5    | REJECT     | `transferId:u64 reason:u8` (0 declined, 1 busy, 2 bad request, 3 no space, 4 version) |
| 7    | PULL       | `token:u64`, the FIRST message of a connection opened by the *receiver* (see "Connect back") |
| 6    | DONE       | `transferId:u64 status:u8 files:u32 bytes:u64` (receiver -> sender) status: 0 ok, 1 I/O error, 2 checksum, 3 protocol |

`str` = `length:u16` + UTF-8 bytes. Paths use `/` as the separator and are relative (`Photos/2024/a.jpg`).
Limits: control payload <= 128 MiB, path <= 1024 bytes, depth <= 64, <= 1 000 000 entries.

Flow: HELLO -> HELLO_ACK -> OFFER -> (the receiver asks the user) -> ACCEPT or REJECT -> for every `file` entry,
in the order of the OFFER, exactly `size` raw bytes followed by `crc32:u32` (zlib CRC-32 of those bytes) ->
DONE. Directories carry no data. Cancelling = closing the connection.

### Connect back (when the sender cannot reach the receiver)

A connection works in both directions, and the receiver's *outgoing* connection is usually allowed by firewalls, routers and
phone network settings when the sender's connection to it is not. So when a sender cannot connect to the receiver it:

1. makes a random 64-bit `token` and sends, about every 0.7 s for up to 25 s, a UDP packet (unicast to the receiver and
   broadcast, port 47811) `LDRP1P|<senderId 32 hex>|<sender tcp port>|<token 16 hex>`;
2. the receiver connects to the packet's source address and the given port and sends `PULL(token)`;
3. the sender (which accepted this connection) checks the token and runs the *sender* side of the normal flow
   (HELLO, OFFER, data, DONE) on it; the receiver runs the normal *receiver* side. The user still has to accept.

A token is used once; a connection with an unknown token is closed. A request that carries the receiver's own id is ignored.

## 3. Safety rules for the receiver

* a path that is empty, absolute (`/..`), or has an empty, `.` or `..` component is refused (REJECT 2);
* every component is made safe for the file system: `< > : " \ | ? *`, control characters -> `_`, trailing
  dots/spaces removed, reserved Windows names (CON, NUL, COM1 ...) get a `_` prefix, at most 200 bytes;
* existing files / folders are never overwritten: `name (1).ext`, `Folder (1)`;
* nothing is written before the user (or a trusted-device rule) accepts the OFFER.

The traffic is **not encrypted**: use it only on a Wi-Fi network you trust.
