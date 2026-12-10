// LocalDrop automated tests (no framework: small and portable; exit code != 0 when something fails).
// Runs on Linux (g++) and on Windows (MinGW): the same transfer tests use real TCP over the loopback interface.
#include <chrono>
#include <cstdio>
#include <fstream>
#include <future>
#include <thread>
#include <cstdlib>

#include "../src/ld_core.h"
#include "../src/ld_fs.h"
#include "../src/ld_net.h"
#include "../src/ld_settings.h"
#include "../src/ui_layout.h"

namespace fs = std::filesystem;
using namespace ld;

static int g_fail = 0, g_pass = 0;
#define CHECK(cond, name)                                                \
  do {                                                                   \
    if (cond) { g_pass++; std::printf("PASS  %s\n", name); }             \
    else { g_fail++; std::printf("FAIL  %s   (%s:%d)\n", name, __FILE__, __LINE__); } \
  } while (0)

// ----------------------------------------------------------------- helpers
static fs::path g_tmp;

static std::string rnd_bytes(size_t n, uint64_t seed) {
  std::string s(n, '\0');
  uint64_t x = seed * 0x9E3779B97F4A7C15ull + 1;
  for (size_t i = 0; i < n; i++) {
    x ^= x << 13; x ^= x >> 7; x ^= x << 17;
    s[i] = char(x >> 24);
  }
  return s;
}
static void write_file(const fs::path& p, const std::string& data) {
  fs::create_directories(p.parent_path());
  std::ofstream f(p, std::ios::binary);
  f.write(data.data(), std::streamsize(data.size()));
}
static std::string read_file(const fs::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
static DeviceInfo make_dev(uint8_t seed, const char* name, uint8_t platform) {
  DeviceInfo d;
  for (int i = 0; i < 16; i++) d.id[size_t(i)] = uint8_t(seed + i);
  d.name = name;
  d.platform = platform;
  return d;
}

struct Prog : Progress {
  uint64_t done = 0, total = 0;
  uint64_t cancelAfter = ~0ull;
  int calls = 0;
  void on_progress(uint64_t d, uint64_t t, const std::string&) override { done = d; total = t; calls++; }
  bool cancelled() override { return done >= cancelAfter; }
};

// a stream that flips one byte of the file data (to test the checksum)
struct CorruptingStream : Stream {
  Stream& in;
  size_t flipAt;
  size_t seen = 0;
  explicit CorruptingStream(Stream& s, size_t at) : in(s), flipAt(at) {}
  bool read_exact(void* b, size_t n) override { return in.read_exact(b, n); }
  bool write_all(const void* b, size_t n) override {
    if (n > 1000 && seen <= flipAt && flipAt < seen + n) {  // only big writes = file data
      std::string copy(static_cast<const char*>(b), n);
      copy[flipAt - seen] ^= 0x55;
      seen += n;
      return in.write_all(copy.data(), n);
    }
    if (n > 1000) seen += n;
    return in.write_all(b, n);
  }
};

struct RecvOutcome { Result r = Result::IoError; Incoming info; };

// Receives one transfer on `listener` in a background thread.
static std::future<RecvOutcome> start_receiver(TcpListener& l, const std::string& root, bool accept,
                                               uint64_t cancelAfter = ~0ull, DeviceInfo self = make_dev(100, "Receiver", P_LINUX)) {
  return std::async(std::launch::async, [&l, root, accept, cancelAfter, self] {
    RecvOutcome o;
    std::unique_ptr<TcpStream> c;
    for (int i = 0; i < 40 && !c; i++) c = l.accept(250);
    if (!c) return o;
    c->set_timeouts(20000, 20000);
    auto sink = make_disk_sink(root);
    Prog pr;
    pr.cancelAfter = cancelAfter;
    o.r = receive_transfer(*c, self, [&](const Incoming&) { return accept; }, *sink, pr, &o.info);
    return o;
  });
}

static Result send_paths(uint16_t port, const std::vector<std::string>& paths, uint8_t* reason = nullptr, Prog* prog = nullptr,
                         size_t corruptAt = ~size_t(0), DeviceInfo* peer = nullptr) {
  auto c = tcp_connect("127.0.0.1", port, 3000);
  if (!c) return Result::IoError;
  c->set_timeouts(20000, 20000);
  SendPlan plan = build_send_plan(paths);
  auto src = make_disk_source(plan);
  Prog local;
  Prog& pr = prog ? *prog : local;
  if (corruptAt != ~size_t(0)) {
    CorruptingStream cs(*c, corruptAt);
    return send_transfer(cs, make_dev(1, "Sender", P_ANDROID), plan.entries, *src, pr, peer, reason);
  }
  return send_transfer(*c, make_dev(1, "Sender", P_ANDROID), plan.entries, *src, pr, peer, reason);
}

static bool same_tree_file(const fs::path& a, const fs::path& b) { return fs::exists(a) && fs::exists(b) && read_file(a) == read_file(b); }

// ----------------------------------------------------------------- tests
static void test_basics() {
  CHECK(crc32_update(0, "123456789", 9) == 0xCBF43926u, "crc32 of \"123456789\" is the standard value");
  CHECK(crc32_update(0, "", 0) == 0, "crc32 of nothing is 0");
  std::string big = rnd_bytes(100003, 7);
  uint32_t whole = crc32_update(0, big.data(), big.size());
  uint32_t part = crc32_update(crc32_update(0, big.data(), 12345), big.data() + 12345, big.size() - 12345);
  uint32_t ref = ~0u;  // slow bitwise reference
  for (unsigned char ch : big) { ref ^= ch; for (int k = 0; k < 8; k++) ref = (ref & 1) ? (ref >> 1) ^ 0xEDB88320u : ref >> 1; }
  CHECK(whole == part && whole == ~ref, "crc32 slicing-by-8 = bitwise reference, also when split in parts");

  uint8_t raw[4] = {0x00, 0xAB, 0x7F, 0xFF}, back[4];
  CHECK(to_hex(raw, 4) == "00ab7fff" && from_hex("00AB7fFF", back, 4) && std::memcmp(raw, back, 4) == 0, "hex round trip");
  CHECK(!from_hex("00ab7f", back, 4) && !from_hex("zzab7fff", back, 4), "bad hex is refused");

  Writer w; w.u8(1); w.u16(0x0203); w.u32(0x04050607); w.u64(0x08090A0B0C0D0E0Full); w.str("hé");
  const uint8_t expect[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 0, 3, 'h', 0xC3, 0xA9};
  CHECK(w.b.size() == sizeof expect && std::memcmp(w.b.data(), expect, sizeof expect) == 0, "numbers are big-endian on the wire");
  Reader r(w.b.data(), w.b.size() - 1);
  r.u8(); r.u16(); r.u32(); r.u64(); r.str();
  CHECK(!r.ok, "reading past the end is detected");
}

static void test_paths() {
  CHECK(sanitize_component("a<b>c:d\"e|f?g*h") == "a_b_c_d_e_f_g_h", "illegal characters become _");
  CHECK(sanitize_component("a\\b") == "a_b", "backslash inside a name becomes _");
  CHECK(sanitize_component("CON") == "_CON" && sanitize_component("con.txt") == "_con.txt" && sanitize_component("Nul") == "_Nul", "reserved device names get a prefix");
  CHECK(sanitize_component("COM1") == "_COM1" && sanitize_component("lpt9.log") == "_lpt9.log" && sanitize_component("COM10") == "COM10" && sanitize_component("COM0") == "COM0", "COM1-9 / LPT1-9 only");
  CHECK(sanitize_component("name. . ") == "name" && sanitize_component("  lead") == "lead" && sanitize_component("") == "_" && sanitize_component("...") == "_", "trailing dots / spaces removed, empty -> _");
  std::string armenian;
  for (int i = 0; i < 150; i++) armenian += "\xD5\xA1";  // 150 x U+0561, 2 bytes each
  std::string cut = sanitize_component(armenian);
  CHECK(cut.size() <= 200 && cut.size() % 2 == 0 && cut.compare(0, 2, "\xD5\xA1") == 0, "long names are cut at a UTF-8 character boundary");
  std::vector<std::string> c;
  CHECK(safe_path("a/b/c.txt", &c) && c.size() == 3 && c[2] == "c.txt", "normal relative path is accepted");
  CHECK(!safe_path("/etc/passwd", nullptr) && !safe_path("//server/share", nullptr), "absolute paths are refused");
  CHECK(!safe_path("../x", nullptr) && !safe_path("a/../b", nullptr) && !safe_path("a/..", nullptr), "'..' is refused");
  CHECK(!safe_path("a//b", nullptr) && !safe_path("a/./b", nullptr) && !safe_path("a/b/", nullptr) && !safe_path("", nullptr), "empty and '.' components are refused");
  CHECK(!safe_path(std::string("a\0b", 3), nullptr), "NUL byte is refused");
  CHECK(safe_path("C:/Windows/x", &c) && c[0] == "C_", "a drive letter cannot escape the folder");
  CHECK(safe_path("..\\..\\x", &c) && c.size() == 1 && c[0].find('\\') == std::string::npos && c[0].find('/') == std::string::npos, "backslash tricks stay inside one harmless name");
  CHECK(safe_path("dir/CON", &c) && c[1] == "_CON", "device names inside folders are fixed too");
  std::string deep, longp(1025, 'x');
  for (int i = 0; i < 65; i++) deep += "d/";
  CHECK(!safe_path(deep + "f", nullptr) && !safe_path(longp, nullptr), "too deep / too long paths are refused");
}

static void test_messages() {
  DeviceInfo d = make_dev(9, "My|Phone\n", P_ANDROID), back;
  auto h = encode_hello(d);
  CHECK(decode_hello(h, &back) && back.id == d.id && back.name == "My_Phone_" && back.platform == P_ANDROID, "HELLO round trip (name is cleaned)");
  auto bad = h; bad[0] = 'X';
  auto badver = h; badver[4] = 2;
  auto cut = h; cut.pop_back();
  CHECK(!decode_hello(bad, &back) && !decode_hello(badver, &back) && !decode_hello(cut, &back), "HELLO: wrong magic / version / truncated are refused");

  std::vector<Entry> es = {{true, "Dir", 0, 0}, {false, "Dir/a.txt", 5, 1700000000123}, {false, "b.bin", 7, -5}};
  std::vector<Entry> out; uint64_t tid = 0, total = 0;
  CHECK(decode_offer(encode_offer(42, es), &tid, &out, &total) && tid == 42 && total == 12 && out.size() == 3 && out[1].mtimeMs == 1700000000123 && out[0].isDir, "OFFER round trip");
  auto ev = es; ev[1].path = "../evil";
  CHECK(!decode_offer(encode_offer(1, ev), &tid, &out, &total), "OFFER with '..' is refused");
  ev = es; ev[0].size = 9;
  auto raw = encode_offer(1, es);
  raw[12] ^= 1;  // wrong declared total
  CHECK(!decode_offer(raw, &tid, &out, &total), "OFFER with a wrong total is refused");
  raw = encode_offer(1, es); raw.push_back(0);
  CHECK(!decode_offer(raw, &tid, &out, &total), "OFFER with trailing bytes is refused");
  Writer w; w.u64(1); w.u32(0x7FFFFFFF); w.u64(0);
  CHECK(!decode_offer(w.b, &tid, &out, &total), "OFFER announcing billions of entries is refused");
  std::vector<Entry> two = {{false, "x", ~0ull - 1, 0}, {false, "y", 10, 0}};
  CHECK(!decode_offer(encode_offer(1, two), &tid, &out, &total), "OFFER whose sizes overflow is refused");
}

static void test_discovery_format() {
  DeviceInfo d = make_dev(3, "Anna's PC", P_WINDOWS), b; uint16_t port = 0;
  std::string line = make_discovery(d, 47812);
  CHECK(line.rfind("LDRP1|", 0) == 0 && parse_discovery(line, &b, &port) && b.id == d.id && port == 47812 && b.name == "Anna's PC" && b.platform == 'W', "discovery packet round trip");
  CHECK(!parse_discovery("hello", &b, &port) && !parse_discovery("LDRP1|zz|1|W|n", &b, &port) && !parse_discovery("LDRP1|" + to_hex(d.id.data(), 16) + "|0|W|n", &b, &port) &&
            !parse_discovery("LDRP1|" + to_hex(d.id.data(), 16) + "|70000|W|n", &b, &port) && !parse_discovery("LDRP1|" + to_hex(d.id.data(), 16) + "|80|WW|n", &b, &port),
        "bad discovery packets are ignored");
  CHECK(clean_name("   ") == "Device" && clean_name(std::string(100, 'x')).size() == 64, "device names: never empty, at most 64 bytes");
  bool isReply = true;
  std::string reply = make_discovery(d, 47812, true);
  CHECK(reply.rfind("LDRP1R|", 0) == 0 && parse_discovery(reply, &b, &port, &isReply) && isReply && b.id == d.id, "a direct reply packet is recognised as a reply");
  CHECK(parse_discovery(line, &b, &port, &isReply) && !isReply, "an announcement is not a reply");
}



// The same inputs and expected results are checked by the Kotlin tests (testvectors/): both sides must agree exactly.
static std::vector<std::string> read_lines(const std::string& path, bool* ok) {
  std::ifstream f(path, std::ios::binary);
  *ok = bool(f);
  std::vector<std::string> v;
  std::string line;
  while (std::getline(f, line)) v.push_back(line);
  return v;
}
static void test_shared_vectors() {
  const char* env = std::getenv("LD_VECTORS");
  std::string dir = env ? env : "../testvectors";
  bool a, b, c, d;
  auto inP = read_lines(dir + "/inputs_paths.txt", &a), exP = read_lines(dir + "/expected_paths.txt", &b);
  auto inN = read_lines(dir + "/inputs_names.txt", &c), exN = read_lines(dir + "/expected_names.txt", &d);
  CHECK(a && b && c && d && inP.size() == exP.size() && inN.size() == exN.size() && !inP.empty(), "shared test vectors are found (run from the windows/ folder or set LD_VECTORS)");
  size_t badP = 0, badN = 0;
  for (size_t i = 0; i < inP.size() && i < exP.size(); i++) {
    std::vector<std::string> comps;
    std::string got = "REJECT";
    if (safe_path(inP[i], &comps)) { got.clear(); for (size_t k = 0; k < comps.size(); k++) got += (k ? "/" : "") + comps[k]; }
    if (got != exP[i]) { badP++; std::printf("      path #%zu '%s': expected '%s', got '%s'\n", i, inP[i].c_str(), exP[i].c_str(), got.c_str()); }
  }
  for (size_t i = 0; i < inN.size() && i < exN.size(); i++)
    if (clean_name(inN[i]) != exN[i]) badN++;
  CHECK(badP == 0 && badN == 0, "path and name rules give the shared expected results");
}

static void test_settings() {
  Settings s;
  s.self = make_dev(0, "Office PC", P_WINDOWS);
  s.self.id.fill(0);
  ensure_device_id(&s);
  Settings s2;
  s2.self.id.fill(0);
  ensure_device_id(&s2);
  std::array<uint8_t, 16> zeroId{};
  CHECK(s.self.id != s2.self.id && s.self.id != zeroId, "a random device id is made once, never all zero");
  auto keep = s.self.id;
  ensure_device_id(&s);
  CHECK(s.self.id == keep, "an existing device id is kept");
  s.receiveDir = "C:\\Users\\\xD5\xA1\\Downloads\\LocalDrop";
  s.tcpPort = 50000;
  s.autoAccept = false;
  s.firewallAsked = true;
  s.lang = "ru";
  s.hintDone = true;
  s.add_trusted(make_dev(7, "Phone", P_ANDROID));
  s.add_trusted(make_dev(7, "Phone again", P_ANDROID));
  Settings back;
  settings_from_text(settings_to_text(s), &back);
  CHECK(back.self.id == s.self.id && back.self.name == "Office PC" && back.receiveDir == s.receiveDir && back.tcpPort == 50000 && !back.autoAccept && back.firewallAsked && back.lang == "ru" && back.hintDone, "settings round trip");
  Settings bad;
  settings_from_text("lang=de\nhint_done=maybe\n", &bad);
  CHECK(bad.lang == "auto" && !bad.hintDone, "an unknown language in the settings file is ignored");
  CHECK(back.trusted.size() == 1 && back.is_trusted(make_dev(7, "x", P_ANDROID).id) && !back.is_trusted(make_dev(8, "x", P_ANDROID).id), "trusted devices: stored once, found by id");
  back.remove_trusted(back.trusted[0].id);
  CHECK(back.trusted.empty(), "a trusted device can be removed");
  Settings g;
  g.tcpPort = 47812;
  settings_from_text("garbage\nport=99\nport=abc\nid=zz\n=\nname=Hi\r\nauto_accept=1\ntrusted=nothex|x\n\xFF\xFE", &g);
  CHECK(g.tcpPort == 47812 && g.self.name == "Hi" && g.trusted.empty(), "a damaged settings file does not break anything");
  Settings inj;
  inj.self.name = "A\nport=1\n";
  inj.receiveDir = "x\ndir=evil";
  Settings r2;
  settings_from_text(settings_to_text(inj), &r2);
  CHECK(r2.tcpPort == 47812 && r2.receiveDir == "x dir=evil", "line breaks in values cannot inject other settings");
}

static void test_transfers() {
  fs::path src = g_tmp / "src", dst = g_tmp / "dst";
  fs::create_directories(dst);
  std::string small = "hello, \xD5\xB2\xD5\xA1\xD6\x80\xD6\x87!";  // Armenian "Բարեւ"-like UTF-8
  write_file(src / "small.txt", small);
  write_file(src / "empty.txt", "");
  write_file(src / "\xD5\xA1\xD5\xA2\xD5\xA3 \xD5\xAF\xD5\xA1\xD6\x80\xD5\xA4.txt", "unicode name");
  write_file(src / "Album" / "x.txt", "x");
  write_file(src / "Album" / "sub" / "deep" / "b.bin", rnd_bytes(3 * 1000 * 1000 + 17, 5));
  fs::create_directories(src / "Album" / "emptydir");
  std::string big = rnd_bytes(48 * 1024 * 1024 + 5, 11);
  write_file(src / "big.bin", big);
  fs::last_write_time(src / "small.txt", fs::file_time_type::clock::now() - std::chrono::hours(48));

  std::vector<std::string> items = {path_to_utf8(src / "small.txt"), path_to_utf8(src / "empty.txt"), path_to_utf8(src / "Album"),
                                    path_to_utf8(src / "big.bin"), path_to_utf8(src / "\xD5\xA1\xD5\xA2\xD5\xA3 \xD5\xAF\xD5\xA1\xD6\x80\xD5\xA4.txt")};
  SendPlan plan = build_send_plan(items);
  CHECK(plan.fileCount == 6 && plan.entries.size() == 10 && plan.totalBytes == small.size() + 0 + 12 + 1 + (3 * 1000 * 1000 + 17) + big.size(), "manifest: 6 files + 4 folders, correct total size");
  CHECK(plan.entries[2].isDir && plan.entries[2].path == "Album" && plan.entries[3].path.rfind("Album/", 0) == 0, "manifest: a folder comes before its content, '/' separators");

  TcpListener l;
  CHECK(l.open(0) && l.port() != 0, "listener opens on a free port");
  auto fut = start_receiver(l, path_to_utf8(dst), true);
  Prog sp;
  DeviceInfo peer;
  auto t0 = std::chrono::steady_clock::now();
  Result sr = send_paths(l.port(), items, nullptr, &sp, ~size_t(0), &peer);
  double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  RecvOutcome ro = fut.get();
  CHECK(sr == Result::Ok && ro.r == Result::Ok, "files + folder + 48 MB file: both sides report success");
  std::printf("      (%.1f MB in %.2f s = %.0f MB/s over loopback)\n", double(plan.totalBytes) / 1e6, secs, double(plan.totalBytes) / 1e6 / secs);
  CHECK(sp.done == plan.totalBytes && sp.total == plan.totalBytes, "sender progress reaches 100%");
  CHECK(peer.name == "Receiver" && ro.info.peer.name == "Sender" && ro.info.peer.platform == P_ANDROID && ro.info.fileCount == 6, "both sides know the other device");
  CHECK(same_tree_file(src / "small.txt", dst / "small.txt") && same_tree_file(src / "big.bin", dst / "big.bin") &&
            same_tree_file(src / "Album" / "sub" / "deep" / "b.bin", dst / "Album" / "sub" / "deep" / "b.bin") &&
            same_tree_file(src / "Album" / "x.txt", dst / "Album" / "x.txt"), "content is identical (small, 3 MB nested, 48 MB)");
  CHECK(fs::exists(dst / "empty.txt") && fs::file_size(dst / "empty.txt") == 0 && fs::is_directory(dst / "Album" / "emptydir"), "empty file and empty folder are created");
  CHECK(fs::exists(dst / fs::u8path("\xD5\xA1\xD5\xA2\xD5\xA3 \xD5\xAF\xD5\xA1\xD6\x80\xD5\xA4.txt")), "Unicode (Armenian) file name survives");
  auto age = fs::file_time_type::clock::now() - fs::last_write_time(dst / "small.txt");
  CHECK(age > std::chrono::hours(47) && age < std::chrono::hours(49), "modification time is kept");

  // second transfer of the same things: nothing is overwritten
  auto fut2 = start_receiver(l, path_to_utf8(dst), true);
  Result sr2 = send_paths(l.port(), items);
  RecvOutcome ro2 = fut2.get();
  CHECK(sr2 == Result::Ok && ro2.r == Result::Ok && fs::exists(dst / "small (1).txt") && fs::is_directory(dst / "Album (1)") && same_tree_file(src / "Album" / "x.txt", dst / "Album (1)" / "x.txt") && fs::exists(dst / "big (1).bin"),
        "receiving the same names again: 'name (1)', no overwriting");

  // declined by the user
  fs::path dst2 = g_tmp / "dst2";
  fs::create_directories(dst2);
  auto fut3 = start_receiver(l, path_to_utf8(dst2), false);
  uint8_t why = 99;
  Result sr3 = send_paths(l.port(), {path_to_utf8(src / "small.txt")}, &why);
  RecvOutcome ro3 = fut3.get();
  CHECK(sr3 == Result::Rejected && why == R_DECLINED && ro3.r == Result::Rejected && fs::is_empty(dst2), "declined: sender is told, nothing is written");

  // corrupted byte on the way
  auto fut4 = start_receiver(l, path_to_utf8(dst2), true);
  Result sr4 = send_paths(l.port(), {path_to_utf8(src / "Album" / "sub" / "deep" / "b.bin")}, nullptr, nullptr, 100000);
  RecvOutcome ro4 = fut4.get();
  CHECK(ro4.r == Result::ChecksumError && sr4 == Result::ChecksumError && !fs::exists(dst2 / "b.bin"), "a damaged byte is detected, the bad file is deleted");

  // cancelled by the receiving side after ~1 MB
  auto fut5 = start_receiver(l, path_to_utf8(dst2), true, 1024 * 1024);
  Result sr5 = send_paths(l.port(), {path_to_utf8(src / "big.bin")});
  RecvOutcome ro5 = fut5.get();
  CHECK(ro5.r == Result::Cancelled && sr5 != Result::Ok && !fs::exists(dst2 / "big.bin"), "cancel: the partial file is removed");

  // the receiver cannot write (the destination is a file, not a folder)
  write_file(g_tmp / "notadir", "x");
  auto fut6 = start_receiver(l, path_to_utf8(g_tmp / "notadir"), true);
  Result sr6 = send_paths(l.port(), {path_to_utf8(src / "small.txt")});
  RecvOutcome ro6 = fut6.get();
  CHECK(ro6.r == Result::IoError && sr6 == Result::IoError, "disk error is reported to both sides");

  // a hostile sender: path traversal
  auto fut7 = start_receiver(l, path_to_utf8(dst2), true);
  {
    auto c = tcp_connect("127.0.0.1", l.port(), 3000);
    send_message(*c, M_HELLO, encode_hello(make_dev(1, "Evil", P_LINUX)));
    uint8_t t; std::vector<uint8_t> p;
    recv_message(*c, &t, &p);
    send_message(*c, M_OFFER, encode_offer(5, {{false, "../../evil.txt", 4, 0}}));
    bool got = recv_message(*c, &t, &p);
    RecvOutcome ro7 = fut7.get();
    CHECK(got && t == M_REJECT && p.size() == 9 && p[8] == R_BAD_REQUEST && ro7.r == Result::ProtocolError && !fs::exists(g_tmp / "evil.txt") && !fs::exists(dst2.parent_path() / "evil.txt"), "path traversal ('../../evil.txt') is rejected");
  }

  // the file becomes shorter while it is sent
  struct ShortSource : Source {
    std::unique_ptr<FileReader> open(size_t) override {
      struct R : FileReader { int n = 0; size_t read(void* b, size_t k) override { if (n++ > 0) return 0; std::memset(b, 1, 10); return std::min<size_t>(k, 10); } };
      return std::unique_ptr<FileReader>(new R());
    }
  };
  auto fut8 = start_receiver(l, path_to_utf8(dst2), true);
  {
    auto c = tcp_connect("127.0.0.1", l.port(), 3000);
    ShortSource ss; Prog pr;
    Result r8 = send_transfer(*c, make_dev(1, "S", P_LINUX), {{false, "f.bin", 1000, 0}}, ss, pr);
    c.reset();
    RecvOutcome ro8 = fut8.get();
    CHECK(r8 == Result::IoError && ro8.r == Result::IoError && !fs::exists(dst2 / "f.bin"), "a file that shrinks while sending: error, no half file");
  }

  // two-way, at the same time (A -> B and B -> A)
  fs::path da = g_tmp / "A", db = g_tmp / "B";
  fs::create_directories(da); fs::create_directories(db);
  TcpListener la, lb;
  la.open(0); lb.open(0);
  auto fa = start_receiver(la, path_to_utf8(da), true);
  auto fb = start_receiver(lb, path_to_utf8(db), true);
  auto sa = std::async(std::launch::async, [&] { return send_paths(lb.port(), {path_to_utf8(src / "Album")}); });
  auto sb = std::async(std::launch::async, [&] { return send_paths(la.port(), {path_to_utf8(src / "big.bin")}); });
  bool allOk = sa.get() == Result::Ok && sb.get() == Result::Ok && fa.get().r == Result::Ok && fb.get().r == Result::Ok;
  CHECK(allOk && same_tree_file(src / "big.bin", da / "big.bin") && same_tree_file(src / "Album" / "x.txt", db / "Album" / "x.txt"), "two-way: both directions at the same time");

  // nobody listens
  l.close();
  CHECK(tcp_connect("127.0.0.1", l.port() == 0 ? 1 : 1, 500) == nullptr, "connecting to a closed port fails quickly");
}


// ----------------------------------------------------------------- window layout (pure arithmetic, any size / DPI)
static bool overlaps(const Rect& a, const Rect& b) {
  if (a.w <= 0 || a.h <= 0 || b.w <= 0 || b.h <= 0) return false;
  return a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom();
}
static void test_layout() {
  int badInside = 0, badOverlap = 0, badSize = 0, combos = 0;
  std::string first;
  for (int dpi : {96, 120, 144, 192})
    for (int wl : {520, 560, 700, 1000})  // widths in 96-dpi units: the window's minimum width scales with the DPI
      for (bool hint : {true, false})
        for (bool settings : {false, true}) {
          const int w = ui_scale(wl, dpi);
          UiState st;
          st.w = w; st.dpi = dpi; st.hint = hint; st.settings = settings; st.h = 100;
          int need = compute_layout(st).needed;
          for (int h : {need, need + 150}) {
            st.h = h;
            UiLayout L = compute_layout(st);
            combos++;
            std::vector<std::pair<const char*, Rect>> r = {
                {"header", L.header}, {"lblDev", L.lblDev}, {"list", L.list}, {"btnFiles", L.btnFiles}, {"btnFolder", L.btnFolder},
                {"status", L.status}, {"cancel", L.cancel}, {"progress", L.progress}, {"toggle", L.toggle}};
            if (L.hintShown) { r.push_back({"hintCard", L.hintCard}); }
            if (settings) {
              for (auto& x : std::vector<std::pair<const char*, Rect>>{{"nameLbl", L.nameLbl}, {"name", L.name}, {"langLbl", L.langLbl}, {"lang", L.lang},
                   {"dirLbl", L.dirLbl}, {"dir", L.dir}, {"browse", L.browse}, {"open", L.open}, {"autoChk", L.autoChk}, {"ip", L.ip}, {"add", L.add},
                   {"fw", L.fw}, {"logLbl", L.logLbl}, {"log", L.log}}) r.push_back(x);
            }
            for (auto& it : r) {
              const Rect& a = it.second;
              if (a.x < 0 || a.y < 0 || a.right() > w || a.bottom() > h || a.w <= 0 || a.h <= 0) {
                badInside++;
                if (first.empty()) first = std::string(it.first) + " outside at w=" + std::to_string(w) + " h=" + std::to_string(h) + " dpi=" + std::to_string(dpi);
              }
            }
            if (L.hintShown && (L.hintBtn.x < L.hintCard.x || L.hintBtn.right() > L.hintCard.right() || L.hintBtn.bottom() > L.hintCard.bottom())) badInside++;
            for (size_t i = 0; i < r.size(); i++)
              for (size_t j = i + 1; j < r.size(); j++)
                if (overlaps(r[i].second, r[j].second) && std::string(r[i].first) != "header") {
                  badOverlap++;
                  if (first.empty()) first = std::string(r[i].first) + " overlaps " + r[j].first + " at w=" + std::to_string(w) + " h=" + std::to_string(h) + " dpi=" + std::to_string(dpi);
                }
            if (L.list.h < ui_scale(100, dpi) || L.btnFiles.w < ui_scale(120, dpi) || L.btnFolder.w < ui_scale(120, dpi)) badSize++;
          }
        }
  if (!first.empty()) std::printf("      layout problem: %s\n", first.c_str());
  std::printf("      (%d layout combinations: 4 DPI x 4 widths x hint on/off x settings on/off x 2 heights)\n", combos);
  CHECK(badInside == 0, "layout: every control is inside the window at every size and DPI");
  CHECK(badOverlap == 0, "layout: no two controls overlap");
  CHECK(badSize == 0, "layout: the device list and the two Send buttons are never squeezed");
  UiState a; a.w = 560; a.h = 900; a.dpi = 96; a.hint = true; a.settings = false;
  UiLayout big = compute_layout(a);
  a.h = 600;
  UiLayout small = compute_layout(a);
  CHECK(big.list.h > small.list.h && big.btnFiles.y > small.btnFiles.y, "layout: extra height goes to the device list");
}

static void test_pull_request() {
  std::array<uint8_t, 16> id{};
  for (int i = 0; i < 16; i++) id[size_t(i)] = uint8_t(i);
  std::string line = make_pull(id, 47812, 0x0123456789abcdefULL);
  CHECK(line == "LDRP1P|000102030405060708090a0b0c0d0e0f|47812|0123456789abcdef", "pull packet has exactly the agreed text (same string as in the Kotlin test)");
  std::array<uint8_t, 16> bid{};
  uint16_t port = 0;
  uint64_t token = 0;
  CHECK(parse_pull(line, &bid, &port, &token) && bid == id && port == 47812 && token == 0x0123456789abcdefULL, "pull packet round trip");
  CHECK(!parse_pull("LDRP1P|zz|1|0123456789abcdef", &bid, &port, &token) && !parse_pull("LDRP1P|000102030405060708090a0b0c0d0e0f|0|0123456789abcdef", &bid, &port, &token) &&
            !parse_pull("LDRP1P|000102030405060708090a0b0c0d0e0f|80|0123", &bid, &port, &token) && !parse_pull("LDRP1|000102030405060708090a0b0c0d0e0f|80|W|x", &bid, &port, &token),
        "bad pull packets are refused");

  // A "connect back" request that arrives by UDP reaches the program (its address, TCP port and token)
  Discovery d(47971, {});
  std::mutex mu;
  std::vector<std::string> got;
  d.set_on_pull([&](const std::string& ip, uint16_t p, uint64_t t) {
    std::lock_guard<std::mutex> g(mu);
    got.push_back(ip + ":" + std::to_string(p) + ":" + std::to_string(t));
  });
  CHECK(d.start(make_dev(1, "PC", P_WINDOWS), 42000, nullptr), "discovery starts for the pull test");
  CHECK(udp_send("127.0.0.1", 47971, make_pull(make_dev(9, "Phone", P_ANDROID).id, 41000, 77)), "a pull packet is sent");
  for (int i = 0; i < 30; i++) {
    { std::lock_guard<std::mutex> g(mu); if (!got.empty()) break; }
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  {
    std::lock_guard<std::mutex> g(mu);
    CHECK(got.size() == 1 && got[0] == "127.0.0.1:41000:77", "the pull request arrives with the sender's address, port and token");
  }
  // a request that carries our own id (we hear our own broadcast) is ignored
  udp_send("127.0.0.1", 47971, make_pull(make_dev(1, "PC", P_WINDOWS).id, 42000, 78));
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  {
    std::lock_guard<std::mutex> g(mu);
    CHECK(got.size() == 1, "a pull request with our own id is ignored");
  }
  d.stop();
}

static void test_discovery() {
  Discovery a(47931, {"127.0.0.1:47932"}), b(47932, {"127.0.0.1:47931"});
  std::atomic<int> changes{0};
  DeviceInfo da = make_dev(10, "Phone", P_ANDROID), db = make_dev(50, "Laptop", P_WINDOWS);
  bool okA = a.start(da, 40001, [&] { changes++; });
  bool okB = b.start(db, 40002, [&] { changes++; });
  CHECK(okA && okB, "discovery sockets start");
  std::vector<Peer> pa, pb;
  for (int i = 0; i < 40; i++) {
    pa = a.peers(); pb = b.peers();
    if (!pa.empty() && !pb.empty()) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  CHECK(pa.size() == 1 && pb.size() == 1, "two devices find each other (and not themselves)");
  CHECK(pa.size() == 1 && pa[0].dev.name == "Laptop" && pa[0].port == 40002 && pa[0].ip == "127.0.0.1" && pa[0].dev.platform == P_WINDOWS, "discovered device: name, port, address, platform");
  CHECK(changes.load() >= 2, "a change notification is raised for the UI");
  b.update_self(make_dev(50, "Renamed", P_WINDOWS));
  bool renamed = false;
  for (int i = 0; i < 50 && !renamed; i++) {
    auto p = a.peers();
    renamed = p.size() == 1 && p[0].dev.name == "Renamed";
    if (!renamed) std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  CHECK(renamed, "a renamed device is updated in the list");
  a.stop(); b.stop();

  // One-way reachability: only A announces towards B. B can still be found by A, because B answers A directly.
  Discovery c(47951, {"127.0.0.1:47952"}), e(47952, {});
  DeviceInfo dc = make_dev(60, "Phone2", P_ANDROID), de = make_dev(80, "PC2", P_WINDOWS);
  bool okC = c.start(dc, 41001, nullptr), okE = e.start(de, 41002, nullptr);
  std::vector<Peer> pc, pe;
  for (int i = 0; i < 40; i++) {
    pc = c.peers(); pe = e.peers();
    if (!pc.empty() && !pe.empty()) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
  }
  CHECK(okC && okE && pc.size() == 1 && pe.size() == 1 && pc[0].dev.name == "PC2" && pc[0].port == 41002,
        "a device that cannot be reached by broadcast is still found (it answers directly)");
  c.stop(); e.stop();
  auto addrs = local_ipv4_addresses();
  std::printf("      (%zu local network address(es) found on this machine)\n", addrs.size());
}

int main() {
  net_init();
  g_tmp = fs::temp_directory_path() / ("localdrop_test_" + std::to_string(now_ms()));
  fs::create_directories(g_tmp);
  test_basics();
  test_paths();
  test_messages();
  test_discovery_format();
  test_layout();
  test_pull_request();
  test_shared_vectors();
  test_settings();
  test_transfers();
  test_discovery();
  std::error_code ec;
  fs::remove_all(g_tmp, ec);
  std::printf("\n%d passed, %d failed\n", g_pass, g_fail);
  return g_fail == 0 ? 0 : 1;
}
