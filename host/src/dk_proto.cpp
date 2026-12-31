#include "dk_proto.h"

#include <algorithm>
#include <cstring>

namespace dk {

std::string id_hex(const std::array<uint8_t, 16>& id) { return to_hex_str(id.data(), 16); }

std::string make_pin() {
  uint8_t r[8];
  std::string pin;
  while (pin.size() < 6) {
    random_bytes(r, 8);
    for (int i = 0; i < 8 && pin.size() < 6; i++)
      if (r[i] < 250) pin += char('0' + r[i] % 10);  // no modulo bias
  }
  return pin;
}

// ============================================================ encrypted channel
void SecureChannel::set_keys(const uint8_t sk[32], const uint8_t si[12], const uint8_t rk[32], const uint8_t ri[12]) {
  sendG_.set_key(sk, 32);
  recvG_.set_key(rk, 32);
  std::memcpy(sIv_, si, 12);
  std::memcpy(rIv_, ri, 12);
  sCtr_ = rCtr_ = 0;
}

static void make_nonce(const uint8_t iv[12], uint64_t ctr, uint8_t out[12]) {
  std::memcpy(out, iv, 12);
  for (int i = 0; i < 8; i++) out[11 - i] ^= uint8_t(ctr >> (8 * i));
}

bool SecureChannel::send(uint8_t type, const uint8_t* payload, size_t n) {
  std::lock_guard<std::mutex> g(mu_);
  size_t plainLen = n + 1;
  if (plainLen + 16 > kMaxRecord) return false;
  buf_.resize(4 + plainLen + 16);
  uint32_t len = uint32_t(plainLen + 16);
  buf_[0] = uint8_t(len >> 24); buf_[1] = uint8_t(len >> 16); buf_[2] = uint8_t(len >> 8); buf_[3] = uint8_t(len);
  std::vector<uint8_t> plain(plainLen);
  plain[0] = type;
  if (n) std::memcpy(plain.data() + 1, payload, n);
  uint8_t nonce[12];
  make_nonce(sIv_, sCtr_++, nonce);
  sendG_.encrypt(nonce, buf_.data(), 4, plain.data(), plainLen, buf_.data() + 4, buf_.data() + 4 + plainLen);
  sentBytes_ += buf_.size();
  return s_.write_all(buf_.data(), buf_.size());
}

bool SecureChannel::recv(uint8_t* type, std::vector<uint8_t>* payload) {
  uint8_t hdr[4];
  if (!s_.read_exact(hdr, 4)) return false;
  uint32_t len = uint32_t(hdr[0]) << 24 | uint32_t(hdr[1]) << 16 | uint32_t(hdr[2]) << 8 | hdr[3];
  if (len < 17 || len > kMaxRecord) return false;
  std::vector<uint8_t> in(len);
  if (!s_.read_exact(in.data(), len)) return false;
  size_t plainLen = len - 16;
  std::vector<uint8_t> plain(plainLen);
  uint8_t nonce[12];
  make_nonce(rIv_, rCtr_++, nonce);
  if (!recvG_.decrypt(nonce, hdr, 4, in.data(), plainLen, in.data() + plainLen, plain.data())) return false;
  *type = plain[0];
  payload->assign(plain.begin() + 1, plain.end());
  return true;
}

// ============================================================ handshake
namespace {
bool send_plain(Stream& s, uint8_t type, const std::vector<uint8_t>& p) {
  uint8_t h[5] = {type, uint8_t(p.size() >> 24), uint8_t(p.size() >> 16), uint8_t(p.size() >> 8), uint8_t(p.size())};
  return s.write_all(h, 5) && s.write_all(p.data(), p.size());
}
bool recv_plain(Stream& s, uint8_t* type, std::vector<uint8_t>* p) {
  uint8_t h[5];
  if (!s.read_exact(h, 5)) return false;
  uint32_t len = uint32_t(h[1]) << 24 | uint32_t(h[2]) << 16 | uint32_t(h[3]) << 8 | h[4];
  if (len > 4096) return false;
  p->resize(len);
  *type = h[0];
  return len == 0 || s.read_exact(p->data(), len);
}
struct Hello {
  std::array<uint8_t, 16> id{};
  std::string name;
  uint8_t pub[32];
  uint8_t nonce[16];
};
std::vector<uint8_t> encode_hello(const Identity& me, const uint8_t pub[32], const uint8_t nonce[16]) {
  BW w;
  w.raw("LDSK", 4);
  w.u8(kVersion);
  w.raw(me.id.data(), 16);
  w.str(me.name.substr(0, 64));
  w.raw(pub, 32);
  w.raw(nonce, 16);
  return w.b;
}
bool decode_hello(const std::vector<uint8_t>& p, Hello* h) {
  BR r(p.data(), p.size());
  char magic[4] = {0};
  r.raw(magic, 4);
  if (!r.ok || std::memcmp(magic, "LDSK", 4) != 0) return false;
  if (r.u8() != kVersion) return false;
  r.raw(h->id.data(), 16);
  h->name = r.str();
  r.raw(h->pub, 32);
  r.raw(h->nonce, 16);
  return r.ok && r.left() == 0;
}
void derive(SecureChannel& ch, const uint8_t shared[32], const uint8_t transcript[32], bool isHost) {
  uint8_t prk[32], c2hKey[32], h2cKey[32], c2hIv[12], h2cIv[12];
  hkdf_extract(transcript, 32, shared, 32, prk);
  auto ex = [&](const char* info, uint8_t* out, size_t n) { hkdf_expand(prk, reinterpret_cast<const uint8_t*>(info), std::strlen(info), out, n); };
  ex("LDSK c2h key", c2hKey, 32);
  ex("LDSK h2c key", h2cKey, 32);
  ex("LDSK c2h iv", c2hIv, 12);
  ex("LDSK h2c iv", h2cIv, 12);
  if (isHost) ch.set_keys(h2cKey, h2cIv, c2hKey, c2hIv);
  else ch.set_keys(c2hKey, c2hIv, h2cKey, h2cIv);
}
}  // namespace

bool handshake_host(Stream& s, const Identity& me, SecureChannel& ch, HandshakeOut* out) {
  uint8_t type;
  std::vector<uint8_t> helloBytes;
  if (!recv_plain(s, &type, &helloBytes) || type != H_HELLO) return false;
  Hello c;
  if (!decode_hello(helloBytes, &c)) return false;
  uint8_t priv[32], pub[32], nonce[16];
  random_bytes(priv, 32);
  random_bytes(nonce, 16);
  x25519_public(pub, priv);
  std::vector<uint8_t> ack = encode_hello(me, pub, nonce);
  if (!send_plain(s, H_HELLO_ACK, ack)) return false;
  uint8_t shared[32];
  if (!x25519(shared, priv, c.pub)) return false;
  Sha256 t;
  t.update(helloBytes.data(), helloBytes.size());
  t.update(ack.data(), ack.size());
  t.final(out->transcript.data());
  out->peerId = c.id;
  out->peerName = c.name;
  derive(ch, shared, out->transcript.data(), true);
  std::memset(priv, 0, 32);
  std::memset(shared, 0, 32);
  return true;
}

bool handshake_client(Stream& s, const Identity& me, SecureChannel& ch, HandshakeOut* out) {
  uint8_t priv[32], pub[32], nonce[16];
  random_bytes(priv, 32);
  random_bytes(nonce, 16);
  x25519_public(pub, priv);
  std::vector<uint8_t> hello = encode_hello(me, pub, nonce);
  if (!send_plain(s, H_HELLO, hello)) return false;
  uint8_t type;
  std::vector<uint8_t> ack;
  if (!recv_plain(s, &type, &ack) || type != H_HELLO_ACK) return false;
  Hello h;
  if (!decode_hello(ack, &h)) return false;
  uint8_t shared[32];
  if (!x25519(shared, priv, h.pub)) return false;
  Sha256 t;
  t.update(hello.data(), hello.size());
  t.update(ack.data(), ack.size());
  t.final(out->transcript.data());
  out->peerId = h.id;
  out->peerName = h.name;
  derive(ch, shared, out->transcript.data(), false);
  std::memset(priv, 0, 32);
  std::memset(shared, 0, 32);
  return true;
}

// ============================================================ authentication
void auth_proof(const uint8_t* secret, size_t n, const uint8_t transcript[32], const uint8_t clientId[16], uint8_t out[32]) {
  uint8_t data[9 + 32 + 16];
  std::memcpy(data, "LDSK-auth", 9);
  std::memcpy(data + 9, transcript, 32);
  std::memcpy(data + 41, clientId, 16);
  hmac_sha256(secret, n, data, sizeof data, out);
}

void HostAuth::set_pin(const std::string& pin) { std::lock_guard<std::mutex> g(mu_); pin_ = pin; }
std::string HostAuth::pin() const { std::lock_guard<std::mutex> g(mu_); return pin_; }
std::vector<HostAuth::Paired> HostAuth::paired() const {
  std::lock_guard<std::mutex> g(mu_);
  std::vector<Paired> v;
  for (const auto& kv : paired_) v.push_back(kv.second);
  return v;
}
void HostAuth::set_paired(const std::vector<Paired>& list) {
  std::lock_guard<std::mutex> g(mu_);
  paired_.clear();
  for (const auto& p : list) paired_[p.idHex] = p;
}
void HostAuth::revoke(const std::string& idHex) {
  { std::lock_guard<std::mutex> g(mu_); paired_.erase(idHex); }
  if (on_paired_changed) on_paired_changed();
}
void HostAuth::clear_paired() {
  { std::lock_guard<std::mutex> g(mu_); paired_.clear(); }
  if (on_paired_changed) on_paired_changed();
}

HostAuth::Result HostAuth::verify(const std::string& ip, uint8_t mode, const uint8_t clientId[16], const std::string& clientName, const uint8_t proof[32],
                                  const uint8_t transcript[32], bool wantPair, std::array<uint8_t, 32>* newKey, int* retryAfterSec, int64_t nowMs) {
  bool changed = false;
  Result res;
  {
    std::lock_guard<std::mutex> g(mu_);
    Fails& f = byIp_[ip];
    if (byIp_.size() > 512) byIp_.clear();
    if (nowMs < f.lockedUntil || (mode == AUTH_PIN && nowMs < globalLockedUntil_)) {
      int64_t until = std::max(f.lockedUntil, mode == AUTH_PIN ? globalLockedUntil_ : int64_t(0));
      if (retryAfterSec) *retryAfterSec = int((until - nowMs + 999) / 1000);
      return Result::Locked;
    }
    bool good = false;
    std::string idh = to_hex_str(clientId, 16);
    uint8_t want[32];
    if (mode == AUTH_PIN) {
      auth_proof(reinterpret_cast<const uint8_t*>(pin_.data()), pin_.size(), transcript, clientId, want);
      good = ct_equal(want, proof, 32);
      res = good ? Result::Ok : Result::BadPin;
    } else {
      auto it = paired_.find(idh);
      if (it == paired_.end()) { res = Result::UnknownDevice; }
      else {
        auth_proof(it->second.key.data(), 32, transcript, clientId, want);
        good = ct_equal(want, proof, 32);
        res = good ? Result::Ok : Result::BadPin;
      }
    }
    if (good) {
      f = Fails();
      if (mode == AUTH_PIN && wantPair && newKey) {
        Paired p;
        p.idHex = idh;
        p.name = clientName;
        random_bytes(p.key.data(), 32);
        paired_[idh] = p;
        *newKey = p.key;
        changed = true;
      }
    } else {
      f.count++;
      if (f.count >= 3) {  // 3 wrong tries from one address: 1 min, then 2, 4 ... up to 15 min
        f.locks++;
        int64_t lock = std::min<int64_t>(60000LL << std::min(f.locks - 1, 4), 15 * 60000);
        f.lockedUntil = nowMs + lock;
        f.count = 0;
      }
      if (mode == AUTH_PIN) {  // and for all addresses together (a PIN has only a million values)
        if (nowMs - globalWindow_ > 10 * 60000) { globalWindow_ = nowMs; globalFails_ = 0; }
        if (++globalFails_ >= 12) { globalLockedUntil_ = nowMs + 5 * 60000; globalFails_ = 0; }
      }
      if (retryAfterSec) *retryAfterSec = f.lockedUntil > nowMs ? int((f.lockedUntil - nowMs + 999) / 1000) : 0;
    }
  }
  if (changed && on_paired_changed) on_paired_changed();
  return res;
}

bool host_authenticate(SecureChannel& ch, HostAuth& auth, const HandshakeOut& hs, const std::string& ip, const std::string& hostName, std::string* clientName,
                       int* failReason, int* retryAfterSec) {
  uint8_t type;
  std::vector<uint8_t> p;
  if (!ch.recv(&type, &p) || type != M_AUTH) return false;
  BR r(p.data(), p.size());
  uint8_t mode = r.u8();
  uint8_t proof[32];
  r.raw(proof, 32);
  bool wantPair = r.u8() != 0;
  if (!r.ok) return false;
  std::array<uint8_t, 32> key{};
  int retry = 0;
  HostAuth::Result res = auth.verify(ip, mode, hs.peerId.data(), hs.peerName, proof, hs.transcript.data(), wantPair, &key, &retry, now_ms());
  if (res == HostAuth::Result::Ok) {
    BW w;
    w.raw(key.data(), 32);
    w.str(hostName);
    if (clientName) *clientName = hs.peerName;
    return ch.send(M_AUTH_OK, w.b);
  }
  BW w;
  int reason = res == HostAuth::Result::Locked ? F_LOCKED : res == HostAuth::Result::UnknownDevice ? F_UNKNOWN_DEVICE : F_BAD_PIN;
  if (failReason) *failReason = reason;
  if (retryAfterSec) *retryAfterSec = retry;
  w.u8(uint8_t(reason));
  w.u16(uint16_t(retry));
  ch.send(M_AUTH_FAIL, w.b);
  return false;
}

ClientLogin client_authenticate(SecureChannel& ch, const HandshakeOut& hs, const Identity& me, uint8_t mode, const uint8_t* secret, size_t secretLen, bool wantPair) {
  ClientLogin out;
  BW w;
  w.u8(mode);
  uint8_t proof[32];
  auth_proof(secret, secretLen, hs.transcript.data(), me.id.data(), proof);
  w.raw(proof, 32);
  w.u8(wantPair ? 1 : 0);
  if (!ch.send(M_AUTH, w.b)) return out;
  uint8_t type;
  std::vector<uint8_t> p;
  if (!ch.recv(&type, &p)) return out;
  BR r(p.data(), p.size());
  if (type == M_AUTH_OK) {
    r.raw(out.pairKey.data(), 32);
    out.hostName = r.str();
    out.ok = r.ok;
  } else if (type == M_AUTH_FAIL) {
    out.failReason = r.u8();
    out.retryAfterSec = r.u16();
  }
  return out;
}

}  // namespace dk
