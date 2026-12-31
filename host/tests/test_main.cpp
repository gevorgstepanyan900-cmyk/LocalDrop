// LocalDesk automated tests (no framework; exit code != 0 when something fails). They run on Linux and on Windows.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <future>
#include <sstream>
#include <thread>

#include "../src/dk_codec.h"
#include "../src/host_layout.h"
#include "../src/second_screen_logic.h"
#include "../src/hotkey_guard.h"
#include "../src/dk_jpeg.h"
#include "../src/phone_image.h"
#include "../src/dk_crypto.h"
#include "../src/dk_lz4.h"
#include "../src/dk_net.h"
#include "../src/dk_proto.h"
#include "../src/dk_session.h"
#include "dk_test_support.h"

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

using namespace dk;

static int g_fail = 0, g_pass = 0;
#define CHECK(cond, name)                                                                  \
  do {                                                                                     \
    if (cond) { g_pass++; std::printf("PASS  %s\n", name); }                               \
    else { g_fail++; std::printf("FAIL  %s   (%s:%d)\n", name, __FILE__, __LINE__); }      \
  } while (0)

static std::vector<uint8_t> unhex(const std::string& s) {
  std::vector<uint8_t> v;
  if (s == "-") return v;
  for (size_t i = 0; i + 1 < s.size(); i += 2) v.push_back(uint8_t(std::stoi(s.substr(i, 2), nullptr, 16)));
  return v;
}

// ----------------------------------------------------------------- crypto against the reference vectors
static void test_crypto() {
  const char* env = std::getenv("DK_VECTORS");
  std::string dir = env ? env : "../testvectors";
  std::ifstream f(dir + "/crypto.txt");
  std::string line;
  int ok = 0, bad = 0, total = 0;
  while (std::getline(f, line)) {
    std::istringstream is(line);
    std::string k;
    is >> k;
    bool pass = false;
    if (k == "sha256") { std::string d, h; is >> d >> h; auto data = unhex(d); uint8_t o[32]; sha256(data.data(), data.size(), o); pass = to_hex_str(o, 32) == h; }
    else if (k == "hmac") { std::string a, b, h; is >> a >> b >> h; auto key = unhex(a), data = unhex(b); uint8_t o[32]; hmac_sha256(key.data(), key.size(), data.data(), data.size(), o); pass = to_hex_str(o, 32) == h; }
    else if (k == "hkdf") { std::string s, i2, inf, h; int len; is >> s >> i2 >> inf >> len >> h; auto salt = unhex(s), ikm = unhex(i2), info = unhex(inf); uint8_t prk[32]; hkdf_extract(salt.data(), salt.size(), ikm.data(), ikm.size(), prk); std::vector<uint8_t> o(static_cast<size_t>(len)); hkdf_expand(prk, info.data(), info.size(), o.data(), o.size()); pass = to_hex_str(o.data(), o.size()) == h; }
    else if (k == "x25519") { std::string a, p, h; is >> a >> p >> h; auto sc = unhex(a), pt = unhex(p); uint8_t o[32]; x25519(o, sc.data(), pt.data()); pass = to_hex_str(o, 32) == h; }
    else if (k == "x25519base") { std::string a, h; is >> a >> h; auto sc = unhex(a); uint8_t o[32]; x25519_public(o, sc.data()); pass = to_hex_str(o, 32) == h; }
    else if (k == "gcm") {
      std::string ks, ivs, as, pts, cts, tgs;
      is >> ks >> ivs >> as >> pts >> cts >> tgs;
      auto key = unhex(ks), iv = unhex(ivs), aad = unhex(as), pt = unhex(pts);
      AesGcm g;
      g.set_key(key.data(), key.size());
      std::vector<uint8_t> ct(pt.size()), back(pt.size());
      uint8_t tag[16];
      g.encrypt(iv.data(), aad.data(), aad.size(), pt.data(), pt.size(), ct.data(), tag);
      pass = to_hex_str(ct.data(), ct.size()) == (cts == "-" ? "" : cts) && to_hex_str(tag, 16) == tgs;
      pass = pass && g.decrypt(iv.data(), aad.data(), aad.size(), ct.data(), ct.size(), tag, back.data()) && back == pt;
      if (!ct.empty()) { ct[0] ^= 1; pass = pass && !g.decrypt(iv.data(), aad.data(), aad.size(), ct.data(), ct.size(), tag, back.data()); }
    } else continue;
    total++;
    if (pass) ok++; else { bad++; std::printf("      bad vector: %s\n", line.substr(0, 50).c_str()); }
  }
  CHECK(total > 100 && bad == 0, "crypto: SHA-256, HMAC, HKDF, X25519 and AES-GCM equal the independent reference (all vectors)");
  std::printf("      (%d reference vectors)\n", total);
  uint8_t a[32], b[32], pa[32], pb[32], s1[32], s2[32];
  random_bytes(a, 32); random_bytes(b, 32);
  x25519_public(pa, a); x25519_public(pb, b);
  x25519(s1, a, pb); x25519(s2, b, pa);
  CHECK(std::memcmp(s1, s2, 32) == 0, "crypto: two random X25519 key pairs agree on the same secret");
  uint8_t zero[32] = {0}, out[32];
  CHECK(!x25519(out, a, zero), "crypto: an all-zero public key is refused");
}

// ----------------------------------------------------------------- compression
static void test_lz4() {
  srand(5);
  int bad = 0, cases = 0;
  for (int round = 0; round < 2000; round++) {
    size_t n = size_t(rand() % 3 == 0 ? rand() % 20 : rand() % 20000);
    std::vector<uint8_t> in(n);
    int kind = rand() % 4;
    for (size_t i = 0; i < n; i++) in[i] = kind == 0 ? uint8_t(rand()) : kind == 1 ? 7 : kind == 2 ? uint8_t((i / 5) & 7) : uint8_t((rand() % 3 == 0) ? rand() : (i % 11));
    std::vector<uint8_t> c(lz4_bound(n)), back(n ? n : 1);
    size_t cs = lz4_compress(in.data(), n, c.data());
    cases++;
    if (cs > lz4_bound(n) || !lz4_decompress(c.data(), cs, back.data(), n) || (n && std::memcmp(in.data(), back.data(), n))) bad++;
    if (n) { c[size_t(rand()) % cs] ^= 0x5a; lz4_decompress(c.data(), cs, back.data(), n); }  // damaged input must not crash
  }
  CHECK(bad == 0, "lz4: 2000 random round trips (and damaged input does not crash)");
}

// ----------------------------------------------------------------- codec
static void test_codec() {
  const int W = 640, H = 360;
  std::vector<uint8_t> src(size_t(W) * H * 4), payload;
  FrameEncoder enc;
  FrameDecoder dec;
  EncoderStats st;
  int64_t now = 0;
  size_t firstBytes = 0, smallBytes = 0, jpegSeen = 0;
  bool allOk = true;
  for (int f = 0; f < 60; f++) {
    synth_render(W, H, f, src.data());
    now += 16;
    if (enc.encode(src.data(), W, H, W * 4, uint32_t(f + 1), now, &payload, &st)) {
      allOk = allOk && dec.apply(payload.data(), payload.size());
      if (f == 0) firstBytes = payload.size();
      if (f == 5) smallBytes = payload.size();
      jpegSeen += st.jpeg;
    }
  }
  CHECK(allOk && firstBytes > 0, "codec: every frame decodes");
  CHECK(jpegSeen > 0 && smallBytes < firstBytes, "codec: a moving photo-like area goes as JPEG, later pictures are much smaller than the first");
  bool exact = false;
  for (int i = 0; i < 100 && !exact; i++) {  // the screen is static now: the lossy tiles are made exact
    now += 100;
    if (enc.encode(src.data(), W, H, W * 4, uint32_t(100 + i), now, &payload, &st)) dec.apply(payload.data(), payload.size());
    exact = dec.screen == src;
  }
  CHECK(exact, "codec: after the picture stops, the client's picture is EXACTLY the screen (lossy tiles refined)");
  CHECK(!enc.encode(src.data(), W, H, W * 4, 999, now + 1000, &payload, &st), "codec: an unchanged screen costs nothing");

  // typing: a small change is a small, lossless packet
  std::vector<uint8_t> a(size_t(W) * H * 4, 200), b = a;
  FrameEncoder e2;
  e2.encode(a.data(), W, H, W * 4, 1, 0, &payload, &st);
  for (int y = 100; y < 112; y++) for (int x = 50; x < 58; x++) { b[(size_t(y) * W + x) * 4] = 0; b[(size_t(y) * W + x) * 4 + 1] = 0; b[(size_t(y) * W + x) * 4 + 2] = 0; }
  e2.encode(b.data(), W, H, W * 4, 2, 16, &payload, &st);
  CHECK(st.jpeg == 0 && st.dirtyTiles <= 4 && payload.size() < 400, "codec: typing a letter sends a few hundred bytes, lossless");

  // resolution change = a full picture again
  std::vector<uint8_t> c(size_t(320) * 200 * 4, 9);
  e2.encode(c.data(), 320, 200, 320 * 4, 3, 32, &payload, &st);
  CHECK(payload.size() > 12 && (payload[8] & 1) == 1 && dec.apply(payload.data(), payload.size()) && dec.width == 320, "codec: a new size starts with a full picture");
}

// ----------------------------------------------------------------- an in-memory stream for protocol tests
struct Pipe : Stream {
  std::vector<uint8_t> data;
  size_t pos = 0;
  bool read_exact(void* b, size_t n) override { if (data.size() - pos < n) return false; std::memcpy(b, data.data() + pos, n); pos += n; return true; }
  bool write_all(const void* b, size_t n) override { auto* p = static_cast<const uint8_t*>(b); data.insert(data.end(), p, p + n); return true; }
};

static void test_channel() {
  uint8_t k1[32], k2[32], i1[12], i2[12];
  random_bytes(k1, 32); random_bytes(k2, 32); random_bytes(i1, 12); random_bytes(i2, 12);
  Pipe wire;
  SecureChannel sender(wire), receiver(wire);
  sender.set_keys(k1, i1, k2, i2);
  receiver.set_keys(k2, i2, k1, i1);
  std::vector<uint8_t> msg(1000);
  for (size_t i = 0; i < msg.size(); i++) msg[i] = uint8_t(i);
  sender.send(M_FRAME, msg);
  sender.send(M_CURSOR, nullptr, 0);
  uint8_t t;
  std::vector<uint8_t> p;
  bool ok1 = receiver.recv(&t, &p) && t == M_FRAME && p == msg;
  bool ok2 = receiver.recv(&t, &p) && t == M_CURSOR && p.empty();
  CHECK(ok1 && ok2, "channel: encrypted records arrive in order, empty ones too");
  CHECK(wire.data.size() > 1000 && std::memcmp(wire.data.data() + 4, msg.data(), 16) != 0, "channel: the content is not visible on the wire");

  Pipe w2;
  SecureChannel s2(w2), r2(w2);
  s2.set_keys(k1, i1, k2, i2);
  r2.set_keys(k2, i2, k1, i1);
  s2.send(M_KEY, msg);
  w2.data[100] ^= 1;  // one flipped bit
  CHECK(!r2.recv(&t, &p), "channel: a single changed bit is detected (record refused)");

  Pipe w3;
  SecureChannel s3(w3), r3(w3);
  s3.set_keys(k1, i1, k2, i2);
  r3.set_keys(k2, i2, k1, i1);
  s3.send(M_KEY, msg);
  s3.send(M_KEY, msg);
  size_t one = w3.data.size() / 2;
  std::vector<uint8_t> swapped(w3.data.begin() + long(one), w3.data.end());
  swapped.insert(swapped.end(), w3.data.begin(), w3.data.begin() + long(one));
  w3.data = swapped;
  CHECK(!r3.recv(&t, &p), "channel: records in a different order (replay) are refused");

  Pipe w4;
  SecureChannel s4(w4), r4(w4);
  s4.set_keys(k1, i1, k2, i2);
  r4.set_keys(k1, i1, k2, i2);  // wrong keys on the receiving side
  s4.send(M_KEY, msg);
  CHECK(!r4.recv(&t, &p), "channel: wrong keys cannot read anything");
}

// ----------------------------------------------------------------- authentication (no sockets, time under control)
static void test_auth() {
  HostAuth a;
  a.set_pin("482913");
  uint8_t transcript[32], cid[16], proof[32];
  random_bytes(transcript, 32);
  random_bytes(cid, 16);
  int retry = 0;
  std::array<uint8_t, 32> key{};
  int64_t t0 = 1000000;
  std::string pin = "482913";
  auth_proof(reinterpret_cast<const uint8_t*>(pin.data()), pin.size(), transcript, cid, proof);
  CHECK(a.verify("10.0.0.5", AUTH_PIN, cid, "Phone", proof, transcript, true, &key, &retry, t0) == HostAuth::Result::Ok, "auth: the right PIN is accepted");
  CHECK(a.paired().size() == 1 && a.paired()[0].name == "Phone", "auth: 'remember this device' stores a pair key");

  uint8_t pp[32];
  auth_proof(key.data(), 32, transcript, cid, pp);
  CHECK(a.verify("10.0.0.5", AUTH_PAIRED, cid, "Phone", pp, transcript, false, nullptr, &retry, t0 + 10) == HostAuth::Result::Ok, "auth: a paired device logs in without the PIN");
  uint8_t other[16];
  random_bytes(other, 16);
  uint8_t pp2[32];
  auth_proof(key.data(), 32, transcript, other, pp2);
  CHECK(a.verify("10.0.0.6", AUTH_PAIRED, other, "Thief", pp2, transcript, false, nullptr, &retry, t0 + 20) == HostAuth::Result::UnknownDevice, "auth: an unknown device cannot use someone else's pair key");
  uint8_t t2[32];
  random_bytes(t2, 32);
  CHECK(a.verify("10.0.0.5", AUTH_PAIRED, cid, "Phone", pp, t2, false, nullptr, &retry, t0 + 30) == HostAuth::Result::BadPin, "auth: a recorded login does not work on another connection (replay)");

  std::string bad = "000000";
  auth_proof(reinterpret_cast<const uint8_t*>(bad.data()), bad.size(), transcript, cid, proof);
  HostAuth::Result r1 = a.verify("10.0.0.9", AUTH_PIN, cid, "X", proof, transcript, false, nullptr, &retry, t0 + 100);
  HostAuth::Result r2 = a.verify("10.0.0.9", AUTH_PIN, cid, "X", proof, transcript, false, nullptr, &retry, t0 + 200);
  HostAuth::Result r3 = a.verify("10.0.0.9", AUTH_PIN, cid, "X", proof, transcript, false, nullptr, &retry, t0 + 300);
  CHECK(r1 == HostAuth::Result::BadPin && r2 == HostAuth::Result::BadPin && r3 == HostAuth::Result::BadPin && retry >= 59, "auth: a wrong PIN is refused; the third wrong try locks that address for a minute");
  auth_proof(reinterpret_cast<const uint8_t*>(pin.data()), pin.size(), transcript, cid, proof);
  CHECK(a.verify("10.0.0.9", AUTH_PIN, cid, "X", proof, transcript, false, nullptr, &retry, t0 + 400) == HostAuth::Result::Locked, "auth: while locked even the right PIN is refused");
  CHECK(a.verify("10.0.0.9", AUTH_PIN, cid, "X", proof, transcript, false, nullptr, &retry, t0 + 61000) == HostAuth::Result::Ok, "auth: after the lock time the right PIN works again");

  HostAuth g;
  g.set_pin("111111");
  int locked = 0;
  for (int i = 0; i < 30; i++) {
    std::string ip = "172.16.0." + std::to_string(i);
    auth_proof(reinterpret_cast<const uint8_t*>(bad.data()), bad.size(), transcript, cid, proof);
    if (g.verify(ip, AUTH_PIN, cid, "X", proof, transcript, false, nullptr, &retry, t0 + i) == HostAuth::Result::Locked) locked++;
  }
  CHECK(locked > 10, "auth: guessing from many addresses is stopped by the overall limit");

  HostAuth rv;
  rv.set_pin("222222");
  std::string good = "222222";
  auth_proof(reinterpret_cast<const uint8_t*>(good.data()), good.size(), transcript, cid, proof);
  rv.verify("1.1.1.1", AUTH_PIN, cid, "P", proof, transcript, true, &key, &retry, t0);
  rv.revoke(to_hex_str(cid, 16));
  auth_proof(key.data(), 32, transcript, cid, pp);
  CHECK(rv.verify("1.1.1.1", AUTH_PAIRED, cid, "P", pp, transcript, false, nullptr, &retry, t0 + 1) == HostAuth::Result::UnknownDevice, "auth: a revoked device is out");
  std::string p6 = make_pin();
  CHECK(p6.size() == 6 && p6.find_first_not_of("0123456789") == std::string::npos, "auth: a new PIN is six digits");
}


// ----------------------------------------------------------------- window layout of the Windows host (any size, any DPI)
static bool overlaps(const Rect& a, const Rect& b) {
  if (a.w <= 0 || a.h <= 0 || b.w <= 0 || b.h <= 0) return false;
  return a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom();
}
static void test_host_layout() {
  int bad = 0, combos = 0;
  std::string first;
  for (int dpi : {96, 120, 144, 192})
    for (int wl : {480, 520, 700, 1000})
      for (int mode = 0; mode < 32; mode++) {
        HostUi u;
        u.phones = mode >> 3;
        u.dpi = dpi; u.w = hscale(wl, dpi); u.connected = mode & 1; u.hint = (mode & 2) != 0; u.settings = (mode & 4) != 0; u.h = 100;
        int need = compute_host_layout(u).needed;
        for (int h : {need, need + 160}) {
          u.h = h;
          HostLayout L = compute_host_layout(u);
          combos++;
          std::vector<std::pair<const char*, Rect>> r = {{"header", L.header}, {"status", L.status}, {"toggle", L.toggle}};
          r.push_back({u.connected ? "disc" : "pin", u.connected ? L.disconnectBtn : L.pinBtn});
          if (L.hintShown) r.push_back({"hint", L.hintCard});
          r.push_back({"event", L.event});
          if (L.phonesShown) r.push_back({"phones", L.phonesCard});
          if (L.secondShown) {
            r.push_back({"second", L.secondCard});
            if (L.secondBtn.right() > L.secondCard.right() || L.secondBtn.bottom() > L.secondCard.bottom() || L.secondBtn.x < L.secondCard.x) bad++;
          }
          for (int k = 0; k < L.rows; k++)
            if (L.callBtn[k].right() > L.phonesCard.right() || L.callBtn[k].bottom() > L.phonesCard.bottom() || (k && overlaps(L.callBtn[k], L.callBtn[k - 1]))) bad++;
          if (u.settings) for (auto& x : std::vector<std::pair<const char*, Rect>>{{"nameLbl", L.nameLbl}, {"name", L.name}, {"langLbl", L.langLbl}, {"lang", L.lang}, {"auto", L.autoChk}, {"rem", L.remLbl}, {"forget", L.forgetBtn}, {"admin", L.adminBtn}, {"fw", L.fwBtn}, {"note", L.note}, {"logLbl", L.logLbl}, {"log", L.log}}) r.push_back(x);
          for (auto& it : r) {
            const Rect& a = it.second;
            if (a.x < 0 || a.y < 0 || a.right() > u.w || a.bottom() > h || a.w <= 0 || a.h <= 0) { bad++; if (first.empty()) first = std::string(it.first) + " outside"; }
          }
          // buttons stay inside the cards they belong to
          if (!u.connected && (L.pinBtn.x < L.status.x || L.pinBtn.right() > L.status.right() || L.pinBtn.bottom() > L.status.bottom())) bad++;
          if (u.connected && (L.disconnectBtn.right() > L.status.right() || L.disconnectBtn.bottom() > L.status.bottom())) bad++;
          if (L.hintShown && (L.hintBtn.right() > L.hintCard.right() || L.hintBtn.bottom() > L.hintCard.bottom())) bad++;
          for (size_t i = 0; i < r.size(); i++)
            for (size_t j = i + 1; j < r.size(); j++) {
              bool nested = (std::string(r[i].first) == "status" && (std::string(r[j].first) == "pin" || std::string(r[j].first) == "disc"));  // the button lies on its card
              if (std::string(r[i].first) != "header" && !nested && overlaps(r[i].second, r[j].second)) { bad++; if (first.empty()) first = std::string(r[i].first) + " overlaps " + r[j].first; }
            }
        }
      }
  if (!first.empty()) std::printf("      layout problem: %s\n", first.c_str());
  std::printf("      (%d layout combinations)\n", combos);
  CHECK(bad == 0, "host window: every control is inside the window, inside its card, and nothing overlaps (4 DPI x 4 widths x 32 states x 2 heights)");
}

// ----------------------------------------------------------------- the real thing over TCP
struct Server {
  TcpListener listener;
  HostAuth auth;
  SynthSource* src = nullptr;
  RecordingSink* sink = nullptr;
  SessionSettings settings;
  std::thread th;
  std::atomic<int> loginResult{0};  // 1 ok, -1 failed
  std::atomic<uint64_t> frames{0};
  void start() {
    listener.open(0);
    th = std::thread([this] {
      std::unique_ptr<TcpStream> c;
      for (int i = 0; i < 100 && !c; i++) c = listener.accept(100);
      if (!c) return;
      c->set_timeouts(15000, 15000);
      SecureChannel ch(*c);
      Identity me;
      me.id.fill(0x42);
      me.name = "Test PC";
      HandshakeOut hs;
      std::string who;
      if (!handshake_host(*c, me, ch, &hs) || !host_authenticate(ch, auth, hs, c->peer_ip, me.name, &who)) { loginResult = -1; return; }
      loginResult = 1;
      HostSession s(ch, *src, *sink, settings);
      s.on_abort = [&] { c->abort(); };
      s.run();
      frames = s.stats().frames;
    });
  }
  ~Server() { if (th.joinable()) th.join(); }
};

struct Client {
  std::unique_ptr<TcpStream> conn;
  std::unique_ptr<SecureChannel> ch;
  Identity me;
  HandshakeOut hs;
  ClientLogin login;
  bool connect(uint16_t port, uint8_t mode, const std::string& secret, bool wantPair) {
    conn = tcp_connect("127.0.0.1", port, 3000);
    if (!conn) return false;
    conn->set_timeouts(15000, 15000);
    ch.reset(new SecureChannel(*conn));
    me.id.fill(0x77);
    me.name = "Test Phone";
    if (!handshake_client(*conn, me, *ch, &hs)) return false;
    login = client_authenticate(*ch, hs, me, mode, reinterpret_cast<const uint8_t*>(secret.data()), secret.size(), wantPair);
    return login.ok;
  }
};

struct ScreenInfo { int selected = -1, count = 0, w = 0, h = 0, scale = 0; };
static bool parse_info(const std::vector<uint8_t>& p, ScreenInfo* si) {
  BR r(p.data(), p.size());
  si->selected = r.u8();
  si->count = r.u8();
  for (int i = 0; i < si->count; i++) { r.i32(); r.i32(); r.i32(); r.i32(); r.u8(); }
  si->w = r.u16(); si->h = r.u16(); si->scale = r.u8();
  return r.ok;
}

// reads messages until the picture of the wanted size equals `want` (acknowledging frames), or the time is up
static bool wait_picture(Client& c, FrameDecoder& dec, ScreenInfo* si, uint32_t wantCrc, int w, int h, int ms, CursorState* cur = nullptr) {
  int64_t until = now_ms() + ms;
  uint8_t t;
  std::vector<uint8_t> p;
  while (now_ms() < until) {
    if (!c.ch->recv(&t, &p)) return false;
    if (t == M_SCREEN_INFO) parse_info(p, si);
    else if (t == M_FRAME) {
      if (!dec.apply(p.data(), p.size())) return false;
      BW a; a.u32(dec.lastFrame); c.ch->send(M_ACK, a.b);
    } else if (t == M_CURSOR && cur) { BR r(p.data(), p.size()); cur->x = r.i32(); cur->y = r.i32(); cur->shape = r.u8(); cur->visible = r.u8() != 0; }
    if (dec.width == w && dec.height == h && crc32_of(dec.screen.data(), dec.screen.size()) == wantCrc) return true;
  }
  return false;
}

static bool wait_pong(Client& c, int ms) {
  BW w; w.u32(0xABCD1234);
  c.ch->send(M_PING, w.b);
  int64_t until = now_ms() + ms;
  uint8_t t;
  std::vector<uint8_t> p;
  while (now_ms() < until) {
    if (!c.ch->recv(&t, &p)) return false;
    if (t == M_PONG && p.size() == 4) return true;
    if (t == M_FRAME) { FrameDecoder d; BR r(p.data(), p.size()); BW a; a.u32(r.u32()); c.ch->send(M_ACK, a.b); }
  }
  return false;
}

static void test_session() {
  const int W = 640, H = 360;
  SynthSource src(W, H);
  RecordingSink sink;
  Server srv;
  srv.src = &src;
  srv.sink = &sink;
  srv.auth.set_pin("135790");
  srv.start();
  Client c;
  bool logged = c.connect(srv.listener.port(), AUTH_PIN, "135790", false);
  CHECK(logged && c.login.hostName == "Test PC", "session: connect, X25519 handshake and PIN login over real TCP");
  FrameDecoder dec;
  ScreenInfo si;
  CursorState cur;
  uint32_t want0 = SynthSource::final_crc(W, H);
  auto t0 = now_ms();
  bool got = wait_picture(c, dec, &si, want0, W, H, 15000, &cur);
  std::printf("      (the first exact picture arrived after %lld ms)\n", (long long)(now_ms() - t0));
  CHECK(got, "session: the client's picture becomes exactly the host's screen");
  CHECK(si.count == 2 && si.selected == 0 && si.w == W && si.h == H && si.scale == 1, "session: screen info lists both monitors");

  // input
  auto send = [&](uint8_t type, const BW& w) { c.ch->send(type, w.b); };
  { BW w; w.i32(10); w.i32(20); send(M_MOUSE_ABS, w); }
  { BW w; w.u8(0); w.u8(1); send(M_MOUSE_BTN, w); }
  { BW w; w.u8(0); w.u8(0); send(M_MOUSE_BTN, w); }
  { BW w; w.u16(0); w.u16(uint16_t(int16_t(-120))); send(M_WHEEL, w); }
  { BW w; w.u16(65); w.u16(30); w.u8(0); send(M_KEY, w); }
  { BW w; w.u16(37); w.u16(75); w.u8(3); send(M_KEY, w); }
  { BW w; w.str("A\xD0\xB1\xF0\x9F\x98\x80"); send(M_TEXT, w); }
  { BW w; w.u32('c'); w.u8(1); send(M_KEYCHAR, w); }
  CHECK(wait_pong(c, 5000), "session: the host answers a ping (it has handled all earlier input before)");
  auto ev = sink.events();
  std::vector<std::string> want = {"abs 10 20", "btn 0 down", "btn 0 up", "wheel 0 -120", "key 65 30 down", "key 37 75 up ext", "text 0041 0431 d83d de00 ", "keychar 99 1"};
  CHECK(ev == want, "session: mouse, buttons, wheel, keys (also extended), Unicode text and Ctrl+C reach the input device in order");

  // the second monitor (a different size): everything starts again at the new size
  { BW w; w.u8(1); send(M_SELECT_MONITOR, w); }
  FrameDecoder dec2;
  ScreenInfo si2;
  bool got2 = wait_picture(c, dec2, &si2, SynthSource::final_crc(W / 2, H / 2), W / 2, H / 2, 15000);
  CHECK(got2 && si2.selected == 1 && si2.w == W / 2, "session: switching the monitor sends the new screen exactly");
  { BW w; w.i32(5); w.i32(7); send(M_MOUSE_ABS, w); }
  wait_pong(c, 5000);
  CHECK(sink.events().back() == "abs " + std::to_string(W + 5) + " 7", "session: mouse positions are relative to the selected monitor");

  // half size: the picture is a quarter of the pixels, the mouse is scaled back
  { BW w; w.u8(70); w.u8(60); w.u8(1); send(M_SET_QUALITY, w); }
  { BW w; w.u8(0); send(M_SELECT_MONITOR, w); }
  FrameDecoder dec3;
  ScreenInfo si3;
  int64_t until = now_ms() + 15000;
  uint8_t t;
  std::vector<uint8_t> p;
  bool halfOk = false;
  while (now_ms() < until && c.ch->recv(&t, &p)) {
    if (t == M_SCREEN_INFO) parse_info(p, &si3);
    if (t == M_FRAME) { dec3.apply(p.data(), p.size()); BW a; a.u32(dec3.lastFrame); c.ch->send(M_ACK, a.b); }
    if (si3.scale == 2 && dec3.width == W / 2 && dec3.height == H / 2 && si3.selected == 0) { halfOk = true; break; }
  }
  CHECK(halfOk, "session: 'half size' mode halves the picture");
  { BW w; w.i32(10); w.i32(11); send(M_MOUSE_ABS, w); }
  wait_pong(c, 5000);
  CHECK(sink.events().back() == "abs 20 22", "session: in half size mode the mouse position is scaled back to the real screen");

  c.conn->abort();
  srv.th.join();
  CHECK(sink.events().back() == "release", "session: when the phone disconnects, every key and button is released");
}

// where windows go when they are moved between the screens
static void test_window_placement() {
  Box main{0, 0, 1920, 1080}, second{1920, 0, 3200, 720}, secondWork{1920, 0, 3200, 680};
  Box a = place_on_screen({100, 50, 900, 650}, main, secondWork);
  CHECK(a.left == 2020 && a.top == 50 && a.width() == 800 && a.height() == 600, "move window: same place and size on the second screen when it fits");
  Box b = place_on_screen({1500, 700, 1900, 1000}, main, secondWork);
  CHECK(b.right <= 3200 && b.bottom <= 680 && b.width() == 400 && b.height() == 300, "move window: pushed inside when it would stick out");
  Box c = place_on_screen({0, 0, 1920, 1040}, main, secondWork);
  CHECK(c.left == 1920 && c.top == 0 && c.width() == 1280 && c.height() == 680, "move window: a large window is made to fit the smaller screen");
  Box d = place_on_screen({1920 + 30, 40, 1920 + 430, 340}, second, {0, 0, 1920, 1040});
  CHECK(d.left == 30 && d.top == 40, "move window: bringing back to the main screen keeps the place");
  Box e = place_on_screen({-1900, 10, -1500, 300}, {-1920, 0, 0, 1080}, {0, 0, 1920, 1040});
  CHECK(e.left == 20 && e.top == 10, "move window: screens left of the main one (negative positions) work too");
  CHECK(second.contains(1920, 0) && !second.contains(1919, 0) && !second.contains(3200, 0), "move window: the screen edges are exact");
}

// the "second screen" mode: a screen appears while connected, the phone moves to it
static void test_second_screen() {
  const int W = 640, H = 360;
  SynthSource src(W, H, 1);
  RecordingSink sink;
  TcpListener listener;
  listener.open(0);
  std::atomic<int> inputs{0}, secondary{-1};
  std::thread th([&] {
    std::unique_ptr<TcpStream> c;
    for (int i = 0; i < 100 && !c; i++) c = listener.accept(100);
    if (!c) return;
    c->set_timeouts(15000, 15000);
    SecureChannel ch(*c);
    Identity me;
    me.id.fill(0x21);
    me.name = "PC";
    HostAuth auth;
    auth.set_pin("112233");
    HandshakeOut hs;
    std::string who;
    if (!handshake_host(*c, me, ch, &hs) || !host_authenticate(ch, auth, hs, c->peer_ip, me.name, &who)) return;
    HostSession s(ch, src, sink, SessionSettings());
    s.on_abort = [&] { c->abort(); };
    s.on_view = [&](const MonitorInfo&, bool sec) { secondary = sec ? 1 : 0; };
    s.on_input = [&] { inputs++; };
    s.run();
  });
  Client c;
  c.connect(listener.port(), AUTH_PIN, "112233", false);
  FrameDecoder dec;
  ScreenInfo si;
  CursorState cur;
  wait_picture(c, dec, &si, SynthSource::final_crc(W, H), W, H, 15000, &cur);
  CHECK(si.count == 1 && secondary == 0 && inputs == 0, "second screen: with one screen the phone sees the main one");
  c.ch->send(M_EXTEND, nullptr, 0);
  int64_t until = now_ms() + 5000;
  uint8_t t;
  std::vector<uint8_t> p;
  auto pump = [&](std::function<bool()> done) {
    while (now_ms() < until && !done() && c.ch->recv(&t, &p)) {
      if (t == M_SCREEN_INFO) parse_info(p, &si);
      if (t == M_FRAME) { dec.apply(p.data(), p.size()); BW a; a.u32(dec.lastFrame); c.ch->send(M_ACK, a.b); }
      if (t == M_CURSOR) { BR r(p.data(), p.size()); cur.x = r.i32(); cur.y = r.i32(); cur.shape = r.u8(); cur.visible = r.u8() != 0; }
    }
  };
  pump([&] { return si.count == 2; });
  CHECK(si.count == 2 && inputs >= 1, "second screen: after 'Extend' the phone is told there are two screens");
  { BW w; w.u8(1); c.ch->send(M_SELECT_MONITOR, w.b); }
  until = now_ms() + 8000;
  FrameDecoder dec2;
  pump([&] { return si.selected == 1 && si.w == W / 2 && secondary == 1 && !cur.visible; });
  CHECK(si.selected == 1 && secondary == 1, "second screen: the phone switches to it and the PC side knows it is not the main screen");
  CHECK(!cur.visible, "second screen: a pointer that is still on the main screen is not drawn on the second one");
  { BW w; w.i32(30); w.i32(40); c.ch->send(M_MOUSE_ABS, w.b); }
  until = now_ms() + 5000;
  pump([&] { return cur.visible && cur.x == 30; });
  CHECK(cur.visible && cur.x == 30 && cur.y == 40 && sink.events().back() == "abs " + std::to_string(W + 30) + " 40",
        "second screen: moving on the phone brings the pointer onto the second screen");
  c.conn->abort();
  th.join();
}

// ----------------------------------------------------------------- the mode chosen on the phone is enforced by the PC
struct ModeRun {
  SynthSource src;
  RecordingSink sink;
  TcpListener listener;
  std::thread th;
  std::atomic<int> modeSeen{0};
  std::mutex mu;
  std::vector<uint8_t> mirrored;
  int mirrorW = 0, mirrorH = 0;
  Client c;
  ScreenInfo si;
  FrameDecoder dec;
  int frames = 0, fails = 0, lastFail = 0, acks = 0;
  bool mainShown = false;  // a picture of the main screen was sent
  ModeRun(int screens) : src(640, 360, screens) {
    listener.open(0);
    th = std::thread([this] {
      std::unique_ptr<TcpStream> conn;
      for (int i = 0; i < 100 && !conn; i++) conn = listener.accept(100);
      if (!conn) return;
      conn->set_timeouts(15000, 15000);
      SecureChannel ch(*conn);
      Identity me;
      me.id.fill(0x33);
      me.name = "PC";
      HostAuth auth;
      auth.set_pin("445566");
      HandshakeOut hs;
      std::string who;
      if (!handshake_host(*conn, me, ch, &hs) || !host_authenticate(ch, auth, hs, conn->peer_ip, me.name, &who)) return;
      HostSession s(ch, src, sink, SessionSettings());
      s.secondWaitMs = 1500;
      s.on_abort = [&] { conn->abort(); };
      s.on_mode = [this](int m) { modeSeen = m; };
      s.on_phone_frame = [this](const uint8_t* d, size_t n, int w, int h) {
        std::lock_guard<std::mutex> g(mu);
        mirrored.assign(d, d + n);
        mirrorW = w;
        mirrorH = h;
      };
      s.run();
    });
    c.connect(listener.port(), AUTH_PIN, "445566", false);
    c.conn->set_timeouts(400, 400);
  }
  void mode(int m) { BW w; w.u8(uint8_t(m)); c.ch->send(M_MODE, w.b); }
  void abs(int x, int y) { BW w; w.i32(x); w.i32(y); c.ch->send(M_MOUSE_ABS, w.b); }
  void click() { BW a; a.u8(0); a.u8(1); c.ch->send(M_MOUSE_BTN, a.b); BW b; b.u8(0); b.u8(0); c.ch->send(M_MOUSE_BTN, b.b); }
  // handle messages for a while (or until `done`)
  void pump(int ms, std::function<bool()> done = [] { return false; }) {
    int64_t until = now_ms() + ms;
    uint8_t t;
    std::vector<uint8_t> p;
    while (now_ms() < until && !done()) {
      if (!c.ch->recv(&t, &p)) { sleep_ms(20); continue; }
      if (t == M_SCREEN_INFO) parse_info(p, &si);
      if (t == M_FRAME) {
        dec.apply(p.data(), p.size());
        frames++;
        if (si.selected == 0) mainShown = true;
        BW a; a.u32(dec.lastFrame); c.ch->send(M_ACK, a.b);
      }
      if (t == M_MODE_FAIL && !p.empty()) { fails++; lastFail = p[0]; }
      if (t == M_PHONE_ACK) acks++;
    }
  }
  ~ModeRun() { c.conn->abort(); if (th.joinable()) th.join(); }
};

static void test_second_mode() {
  ModeRun r(1);  // the second screen has to be added first
  r.mode(MODE_SECOND);
  r.abs(5, 5);  // too early: nothing may happen on the main screen
  r.click();
  r.pump(6000, [&] { return r.frames > 0 && r.si.selected == 1; });
  r.pump(300);
  CHECK(r.frames > 0 && r.si.selected == 1 && !r.mainShown && r.modeSeen == MODE_SECOND, "mode second: the PC adds the second screen itself; not one picture of the main screen is sent");
  CHECK(r.sink.events().empty(), "mode second: input sent before the screen was ready is dropped (nothing on the main screen)");
  CHECK(r.sink.confined() == "confine 640 0 320 180", "mode second: the input device is confined to the second screen");
  r.click();  // a tap without any move: it must land on the second screen, not where the PC's pointer is
  r.pump(500);
  auto ev = r.sink.events();
  CHECK(ev.size() == 3 && ev[0] == "abs 800 90" && ev[1] == "btn 0 down" && ev[2] == "btn 0 up", "mode second: a tap is made on the second screen (the pointer is moved there first)");
  r.abs(-500, 9999);
  r.pump(300);
  CHECK(r.sink.events().back() == "abs 640 179", "mode second: the pointer cannot leave the second screen");
  { BW w; w.u8(0); r.c.ch->send(M_SELECT_MONITOR, w.b); }
  r.pump(600);
  CHECK(r.si.selected == 1 && !r.mainShown, "mode second: the main screen cannot be selected");
  size_t before = r.sink.events().size();
  r.src.set_screens(1);  // the second screen is switched off
  r.pump(5000, [&] { return r.fails > 0; });
  int framesThen = r.frames;
  r.abs(10, 10);
  r.click();
  r.pump(700);
  auto after = r.sink.events();
  bool onlyRelease = true;
  for (size_t i = before; i < after.size(); i++) onlyRelease = onlyRelease && after[i] == "release";
  CHECK(r.fails == 1 && r.lastFail == MF_SECOND_SCREEN_GONE && r.frames == framesThen && !r.mainShown && onlyRelease,
        "mode second: when that screen disappears the phone is told; no main-screen picture and no input follows");
  r.mode(MODE_MAIN);
  r.pump(3000, [&] { return r.mainShown; });
  r.abs(10, 10);
  r.pump(300);
  CHECK(r.mainShown && r.si.selected == 0 && r.sink.events().back() == "abs 10 10" && r.sink.confined() == "confine none", "mode: choosing the main screen afterwards works normally");
}

static void test_second_mode_impossible() {
  ModeRun r(1);
  r.src.can_extend = false;
  r.mode(MODE_SECOND);
  r.abs(5, 5);
  r.click();
  r.pump(6000, [&] { return r.fails > 0; });
  r.pump(400);
  CHECK(r.fails == 1 && r.lastFail == MF_NO_SECOND_SCREEN && r.frames == 0 && r.sink.events().empty(),
        "mode second: without a second screen the phone is told; nothing is shown and nothing is clicked (no silent fall back)");
}

static void test_mirror_mode() {
  ModeRun r(2);
  r.mode(MODE_MIRROR);
  std::vector<uint8_t> jpg = {0xFF, 0xD8, 1, 2, 3, 4, 5, 0xFF, 0xD9};
  r.pump(300);
  BW w;
  w.u32(7);
  w.u16(720);
  w.u16(1600);
  w.raw(jpg.data(), jpg.size());
  r.c.ch->send(M_PHONE_FRAME, w.b);
  r.abs(5, 5);
  r.click();
  r.pump(1000, [&] { return r.acks > 0; });
  r.pump(300);
  std::lock_guard<std::mutex> g(r.mu);
  CHECK(r.modeSeen == MODE_MIRROR && r.mirrored == jpg && r.mirrorW == 720 && r.mirrorH == 1600 && r.acks == 1,
        "mode mirror: the phone's picture arrives unchanged at the PC and is acknowledged");
  CHECK(r.frames == 0 && r.sink.events().empty(), "mode mirror: the PC sends no screen and accepts no input");
}

static void test_phone_image() {
  const int W = 96, H = 64;
  std::vector<uint8_t> px(size_t(W) * H * 4, 255), jpg, back;
  for (int y = 0; y < H; y++)
    for (int x = 0; x < W; x++) {
      uint8_t* p = &px[(size_t(y) * W + x) * 4];
      p[0] = x < W / 2 ? 200 : 20;  // blue on the left
      p[1] = 40;
      p[2] = x < W / 2 ? 30 : 220;  // red on the right
    }
  jpeg_encode_bgra(px.data(), W * 4, W, H, 90, &jpg);
  int w = 0, h = 0;
  bool ok = decode_phone_jpeg(jpg.data(), jpg.size(), &back, &w, &h);
  auto near = [&](int x, int c, int v) { return std::abs(int(back[(size_t(30) * W + x) * 4 + c]) - v) < 14; };
  CHECK(ok && w == W && h == H && near(10, 0, 200) && near(10, 2, 30) && near(80, 0, 20) && near(80, 2, 220), "mirror: the phone's JPEG becomes the right colours in Windows order");
  uint8_t junk[64] = {0xFF, 0xD8, 1, 2};
  CHECK(!decode_phone_jpeg(junk, sizeof junk, &back, &w, &h) && !decode_phone_jpeg(jpg.data(), 3, &back, &w, &h), "mirror: damaged pictures are refused");
}

static void test_hotkey_guard() {
  auto run = [](std::initializer_list<std::pair<int, bool>> keys) {
    HotkeyGuard g;
    std::string s;
    for (auto& k : keys) {
      KeyStroke ks;
      ks.vk = uint16_t(k.first);
      ks.up = k.second;
      for (auto& o : g.push(ks)) {
        if (o.action == GuardAction::MinimizeSecond) s += "[min]";
        else if (o.action == GuardAction::NextWindowSecond) s += "[next]";
        else s += std::to_string(o.key.vk) + (o.key.up ? "u " : "d ");
      }
    }
    return s;
  };
  CHECK(run({{0x5B, false}, {'D', false}, {'D', true}, {0x5B, true}}) == "[min]", "shortcuts: Win+D minimises only the second screen (and no Start menu pops up)");
  CHECK(run({{0x12, false}, {0x09, false}, {0x09, true}, {0x12, true}}) == "[next]", "shortcuts: Alt+Tab switches only between windows of the second screen");
  CHECK(run({{0x5B, false}, {0x5B, true}}) == "91d 91u ", "shortcuts: the Win key alone still opens the Start menu");
  CHECK(run({{0x12, false}, {0x73, false}, {0x73, true}, {0x12, true}}) == "18d 115d 115u 18u ", "shortcuts: Alt+F4 and other shortcuts pass unchanged");
  CHECK(run({{0x11, false}, {'C', false}, {'C', true}, {0x11, true}}) == "17d 67d 67u 17u ", "shortcuts: Ctrl+C passes unchanged");
  CHECK(run({{0x5B, false}, {0x10, false}, {0x27, false}, {0x27, true}, {0x10, true}, {0x5B, true}}) == "91d 16d 39d 39u 16u 91u ", "shortcuts: Win+Shift+Right (move window) passes");
}

static void test_flow_control() {
  SynthSource src(640, 360);
  RecordingSink sink;
  Server srv;
  srv.src = &src;
  srv.sink = &sink;
  srv.auth.set_pin("246810");
  srv.start();
  Client c;
  c.connect(srv.listener.port(), AUTH_PIN, "246810", false);
  { BW w; w.u8(MODE_MAIN); c.ch->send(M_MODE, w.b); }  // as a phone does first
  int frames = 0;
  int64_t until = now_ms() + 700;  // a client that never acknowledges
  uint8_t t;
  std::vector<uint8_t> p;
  c.conn->set_timeouts(300, 300);
  while (now_ms() < until) {
    if (!c.ch->recv(&t, &p)) { c.conn->set_timeouts(300, 300); continue; }
    if (t == M_FRAME) frames++;
  }
  CHECK(frames <= 2 && frames >= 1, "flow control: without acknowledgements the host sends at most 2 pictures (no growing queue, no delay)");
  c.conn->abort();
  srv.th.join();
}

static void test_login_over_tcp() {
  SynthSource src(320, 200);
  RecordingSink sink;
  Server srv;
  srv.src = &src;
  srv.sink = &sink;
  srv.auth.set_pin("777777");
  srv.start();
  Client c;
  bool ok = c.connect(srv.listener.port(), AUTH_PIN, "123456", false);
  CHECK(!ok && c.login.failReason == F_BAD_PIN, "login: a wrong PIN over TCP is refused with the reason");
  srv.th.join();
  CHECK(srv.loginResult == -1, "login: the host never starts streaming after a failed login");

  Server srv2;
  srv2.src = &src;
  srv2.sink = &sink;
  srv2.auth.set_pin("777777");
  srv2.start();
  Client c2;
  bool ok2 = c2.connect(srv2.listener.port(), AUTH_PIN, "777777", true);
  CHECK(ok2 && std::count(c2.login.pairKey.begin(), c2.login.pairKey.end(), 0) < 32, "login: with 'remember' the host hands out a pair key");
  c2.conn->abort();
  srv2.th.join();
  auto saved = srv2.auth.paired();
  Server srv3;
  srv3.src = &src;
  srv3.sink = &sink;
  srv3.auth.set_pin("999999");
  srv3.auth.set_paired(saved);
  srv3.start();
  Client c3;
  std::string key(reinterpret_cast<const char*>(c2.login.pairKey.data()), 32);
  bool ok3 = c3.connect(srv3.listener.port(), AUTH_PAIRED, key, false);
  CHECK(ok3, "login: the remembered phone connects later with no PIN at all");
  c3.conn->abort();
  srv3.th.join();
}

static void test_call_phone() {
  TcpListener phone;
  phone.open(0);
  std::string got;
  std::thread th([&] {
    for (int k = 0; k < 2; k++) {
      std::unique_ptr<TcpStream> c;
      for (int i = 0; i < 50 && !c; i++) c = phone.accept(100);
      if (!c) return;
      c->set_timeouts(2000, 2000);
      char head[4];
      if (!c->read_exact(head, 4)) return;
      if (std::memcmp(head, "LDSI", 4) == 0) {
        const char* line = "LDSK-PHONE|0123456789abcdef0123456789abcdef|Armen's phone\n";
        c->write_all(line, std::strlen(line));
      } else {
        char id[32];
        uint8_t n = 0;
        c->read_exact(id, 32);
        c->read_exact(&n, 1);
        std::string name(n, ' ');
        c->read_exact(&name[0], n);
        got = std::string(head, 4) + " " + std::string(id, 32) + " " + name;
      }
    }
  });
  PhoneInfo info;
  bool found = identify_phone("127.0.0.1", phone.port(), 1000, &info);
  auto call = call_phone("127.0.0.1", phone.port(), "00112233445566778899aabbccddeeff", "Office PC");
  th.join();
  CHECK(found && info.name == "Armen's phone" && info.id == "0123456789abcdef0123456789abcdef", "call: the PC recognises a LocalDesk phone");
  CHECK(call && got == "LDSC 00112233445566778899aabbccddeeff Office PC", "call: the invitation carries the PC's id and name");
  PhoneInfo none;
  uint16_t dead = phone.port();
  phone.close();
  CHECK(!identify_phone("127.0.0.1", dead, 300, &none), "call: nothing is reported where no phone listens");
}

#ifndef _WIN32
static void test_announcer() {
  // a phone asks "LDSKQ|" and the PC answers it directly
  int s = socket(AF_INET, SOCK_DGRAM, 0);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  a.sin_port = 0;
  bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a);
  socklen_t len = sizeof a;
  getsockname(s, reinterpret_cast<sockaddr*>(&a), &len);
  timeval tv{3, 0};
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
  HostAnnouncer ann(47975);
  bool started = ann.start("00112233445566778899aabbccddeeff", "Office|PC", 47814);
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  to.sin_port = htons(47975);
  const char* q = "LDSKQ|phone";
  sendto(s, q, std::strlen(q), 0, reinterpret_cast<sockaddr*>(&to), sizeof to);
  char buf[256] = {0};
  int n = 0;
  for (int i = 0; i < 5; i++) { n = int(recv(s, buf, sizeof buf - 1, 0)); if (n > 0 && std::strncmp(buf, "LDSK1R|", 7) == 0) break; }
  std::string reply(buf, size_t(n > 0 ? n : 0));
  CHECK(started && reply == "LDSK1R|00112233445566778899aabbccddeeff|47814|W|Office_PC", "discovery: the PC answers a query directly, with a clean name");
  ann.stop();
  std::mutex mu;
  std::vector<std::string> events;
  ann.on_phone = [&](const PhoneInfo& p) { std::lock_guard<std::mutex> g(mu); events.push_back("phone " + p.name + " " + std::to_string(p.port)); };
  ann.on_pull = [&](const std::string&, uint16_t port, const std::string&) { std::lock_guard<std::mutex> g(mu); events.push_back("pull " + std::to_string(port)); };
  ann.start("00112233445566778899aabbccddeeff", "PC", 47814);
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  auto say = [&](const std::string& t) { sendto(s, t.data(), t.size(), 0, reinterpret_cast<sockaddr*>(&to), sizeof to); std::this_thread::sleep_for(std::chrono::milliseconds(150)); };
  std::string id(32, 'a'), tok1(32, '1'), tok2(32, '2'), tok3(32, '3');
  say("LDSKH|" + id + "|47815|My|Phone");
  say("LDSKQ|" + id + "|40000|Other");
  say("LDSKQ|" + id);  // an old phone app: asks, but cannot be called
  say("LDSKP|" + id + "|5001|" + tok1 + "|00112233445566778899aabbccddeeff");
  say("LDSKP|" + id + "|5002|" + tok2 + "|ffffffffffffffffffffffffffffffff");  // meant for another PC
  say("LDSKP|" + id + "|5003|" + tok3 + "|");
  say("LDSKP|" + id + "|99999|" + tok3);
  std::vector<std::string> want = {"phone My_Phone 47815", "phone Other 40000", "pull 5001", "pull 5003"};
  std::lock_guard<std::mutex> g(mu);
  CHECK(events == want, "discovery: phones are noticed; a connect-back request is obeyed only when it is meant for this PC and well formed");
  close(s);
}
#endif

int main() {
  net_init();
  test_crypto();
  test_lz4();
  test_codec();
  test_channel();
  test_auth();
  test_host_layout();
  test_session();
  test_window_placement();
  test_second_screen();
  test_second_mode();
  test_second_mode_impossible();
  test_mirror_mode();
  test_hotkey_guard();
  test_phone_image();
  test_flow_control();
  test_login_over_tcp();
  test_call_phone();
#ifndef _WIN32
  test_announcer();
#endif
  std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
  return g_fail == 0 ? 0 : 1;
}
