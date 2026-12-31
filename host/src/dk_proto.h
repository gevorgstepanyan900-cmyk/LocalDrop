// LocalDesk protocol: byte helpers, encrypted channel, handshake (X25519) and authentication (PIN / paired device).
#pragma once
#include <array>
#include <cstring>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "dk_crypto.h"
#include "dk_net.h"

namespace dk {

constexpr uint8_t kVersion = 1;
constexpr size_t kMaxRecord = 32u * 1024 * 1024;

enum HandshakeMsg : uint8_t { H_HELLO = 1, H_HELLO_ACK = 2 };

enum MsgType : uint8_t {
  // host -> client
  M_AUTH_OK = 0x01, M_AUTH_FAIL = 0x02,
  M_MODE_FAIL = 0x14, M_PHONE_ACK = 0x15,
  M_FRAME = 0x10, M_CURSOR = 0x11, M_SCREEN_INFO = 0x12, M_PONG = 0x13,
  // client -> host
  M_AUTH = 0x20, M_ACK = 0x21,
  M_MOUSE_ABS = 0x30, M_MOUSE_BTN = 0x31, M_WHEEL = 0x32, M_KEY = 0x33, M_TEXT = 0x34, M_KEYCHAR = 0x35, M_RELEASE_ALL = 0x36,
  M_SET_QUALITY = 0x40, M_SELECT_MONITOR = 0x41, M_REQUEST_FULL = 0x42, M_PING = 0x43, M_EXTEND = 0x44, M_MODE = 0x45,
  M_PHONE_FRAME = 0x50,  // frameId u32, width u16, height u16, JPEG
};

enum AuthMode : uint8_t { AUTH_PIN = 0, AUTH_PAIRED = 1 };
// what the phone wants from this connection (chosen on the phone before anything is shown or done)
enum SessionMode : uint8_t { MODE_UNKNOWN = 0, MODE_MAIN = 1, MODE_SECOND = 2, MODE_MIRROR = 3, MODE_WAITING = 255 };
enum ModeFail : uint8_t { MF_NO_SECOND_SCREEN = 1, MF_SECOND_SCREEN_GONE = 2 };
enum FailReason : uint8_t { F_BAD_PIN = 1, F_LOCKED = 2, F_UNKNOWN_DEVICE = 3, F_BUSY = 4, F_VERSION = 5 };

// ---------------------------------------------------------------- big-endian bytes
class BW {
 public:
  void u8(uint8_t v) { b.push_back(v); }
  void u16(uint16_t v) { u8(uint8_t(v >> 8)); u8(uint8_t(v)); }
  void u32(uint32_t v) { u16(uint16_t(v >> 16)); u16(uint16_t(v)); }
  void i32(int32_t v) { u32(uint32_t(v)); }
  void raw(const void* p, size_t n) { auto* c = static_cast<const uint8_t*>(p); b.insert(b.end(), c, c + n); }
  void str(const std::string& s) { size_t n = s.size() > 65535 ? 65535 : s.size(); u16(uint16_t(n)); raw(s.data(), n); }
  std::vector<uint8_t> b;
};

class BR {
 public:
  BR(const uint8_t* p, size_t n) : p_(p), e_(p + n) {}
  uint8_t u8() { if (p_ >= e_) { ok = false; return 0; } return *p_++; }
  uint16_t u16() { uint16_t h = u8(); return uint16_t(h << 8 | u8()); }
  uint32_t u32() { uint32_t h = u16(); return h << 16 | u16(); }
  int32_t i32() { return int32_t(u32()); }
  bool raw(void* out, size_t n) { if (size_t(e_ - p_) < n) { ok = false; return false; } std::memcpy(out, p_, n); p_ += n; return true; }
  std::string str() { uint16_t n = u16(); if (size_t(e_ - p_) < n) { ok = false; return {}; } std::string s(reinterpret_cast<const char*>(p_), n); p_ += n; return s; }
  size_t left() const { return size_t(e_ - p_); }
  bool ok = true;

 private:
  const uint8_t* p_;
  const uint8_t* e_;
};

// ---------------------------------------------------------------- encrypted records: len u32 | AES-GCM(type u8 | payload) | tag 16
class SecureChannel {
 public:
  explicit SecureChannel(Stream& s) : s_(s) {}
  void set_keys(const uint8_t sendKey[32], const uint8_t sendIv[12], const uint8_t recvKey[32], const uint8_t recvIv[12]);
  bool send(uint8_t type, const uint8_t* payload, size_t n);                       // thread safe
  bool send(uint8_t type, const std::vector<uint8_t>& p) { return send(type, p.data(), p.size()); }
  bool recv(uint8_t* type, std::vector<uint8_t>* payload);                         // false: closed, damaged, forged
  uint64_t bytes_sent() const { return sentBytes_; }

 private:
  Stream& s_;
  AesGcm sendG_, recvG_;
  uint8_t sIv_[12] = {0}, rIv_[12] = {0};
  uint64_t sCtr_ = 0, rCtr_ = 0;
  std::mutex mu_;
  std::vector<uint8_t> buf_;
  uint64_t sentBytes_ = 0;
};

// ---------------------------------------------------------------- handshake
struct Identity {
  std::array<uint8_t, 16> id{};
  std::string name;
};
struct HandshakeOut {
  std::array<uint8_t, 16> peerId{};
  std::string peerName;
  std::array<uint8_t, 32> transcript{};  // hash of both hello messages: binds the authentication to this very connection
};
bool handshake_host(Stream& s, const Identity& me, SecureChannel& ch, HandshakeOut* out);
bool handshake_client(Stream& s, const Identity& me, SecureChannel& ch, HandshakeOut* out);

// ---------------------------------------------------------------- authentication
void auth_proof(const uint8_t* secret, size_t n, const uint8_t transcript[32], const uint8_t clientId[16], uint8_t out[32]);

class HostAuth {
 public:
  enum class Result { Ok, BadPin, Locked, UnknownDevice };
  struct Paired {
    std::string idHex, name;
    std::array<uint8_t, 32> key{};
  };
  void set_pin(const std::string& pin);
  std::string pin() const;
  std::vector<Paired> paired() const;
  void set_paired(const std::vector<Paired>& list);
  void revoke(const std::string& idHex);
  void clear_paired();
  std::function<void()> on_paired_changed;  // call from the outside to save the list

  // proof is checked in constant time; failures from one address and overall are limited
  Result verify(const std::string& ip, uint8_t mode, const uint8_t clientId[16], const std::string& clientName, const uint8_t proof[32],
                const uint8_t transcript[32], bool wantPair, std::array<uint8_t, 32>* newKey, int* retryAfterSec, int64_t nowMs);

 private:
  mutable std::mutex mu_;
  std::string pin_ = "000000";
  std::map<std::string, Paired> paired_;
  struct Fails { int count = 0; int64_t lockedUntil = 0; int locks = 0; };
  std::map<std::string, Fails> byIp_;
  int globalFails_ = 0;
  int64_t globalWindow_ = 0, globalLockedUntil_ = 0;
};

// the whole login on the host: wait for M_AUTH, verify, answer M_AUTH_OK / M_AUTH_FAIL
bool host_authenticate(SecureChannel& ch, HostAuth& auth, const HandshakeOut& hs, const std::string& ip, const std::string& hostName, std::string* clientName,
                       int* failReason = nullptr, int* retryAfterSec = nullptr);
// the client side: `secret` is the PIN (mode PIN) or the stored pair key (mode PAIRED)
struct ClientLogin {
  bool ok = false;
  uint8_t failReason = 0;
  int retryAfterSec = 0;
  std::array<uint8_t, 32> pairKey{};  // when `wantPair`
  std::string hostName;
};
ClientLogin client_authenticate(SecureChannel& ch, const HandshakeOut& hs, const Identity& me, uint8_t mode, const uint8_t* secret, size_t secretLen, bool wantPair);

std::string id_hex(const std::array<uint8_t, 16>& id);
std::string make_pin();  // 6 random digits

}  // namespace dk
