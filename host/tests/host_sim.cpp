// A simulated PC for the cross-language tests: real protocol, real encoder, synthetic screen, recording input.
//   host_sim <tcp-port> <pin> [discovery-port] [pair-file]
// prints LISTENING, then FINAL_CRC lines (the picture every client must end up with), and after the connection EVENT lines.
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <fstream>
#include <sstream>

#include "../src/dk_net.h"
#include "../src/dk_session.h"
#include "../src/phone_image.h"
#include "dk_test_support.h"

using namespace dk;

int main(int argc, char** argv) {
  if (argc < 3) { std::fprintf(stderr, "usage: host_sim <port> <pin> [discovery-port]\n"); return 64; }
  net_init();
  const int W = 960, H = 540;
  TcpListener l;
  if (!l.open(uint16_t(std::atoi(argv[1])))) { std::fprintf(stderr, "cannot listen\n"); return 2; }
  HostAnnouncer ann(argc > 3 ? uint16_t(std::atoi(argv[3])) : uint16_t(kDiscoveryPort));
  std::mutex pulledMu;
  std::unique_ptr<TcpStream> pulled;  // a connection the phone asked us to make
  ann.on_pull = [&](const std::string& ip, uint16_t port, const std::string& token) {
    std::unique_ptr<TcpStream> s = pull_connect(ip, port, token);
    std::lock_guard<std::mutex> g(pulledMu);
    if (s) pulled = std::move(s);
  };
  Identity me;
  for (int i = 0; i < 16; i++) me.id[size_t(i)] = uint8_t(0xA0 + i);
  me.name = "Sim PC";
  if (argc > 3) ann.start(id_hex(me.id), me.name, l.port());
  std::printf("FINAL_CRC 0 %08x\nFINAL_CRC 1 %08x\nLISTENING\n", SynthSource::final_crc(W, H), SynthSource::final_crc(W / 2, H / 2));
  std::fflush(stdout);
  HostAuth auth;
  auth.set_pin(argv[2]);
  std::string pairFile = argc > 4 ? argv[4] : "";
  if (!pairFile.empty()) {  // remembered devices survive between runs (to test the "no PIN any more" login)
    std::ifstream in(pairFile);
    std::vector<HostAuth::Paired> list;
    std::string idh, key, name;
    while (in >> idh >> key >> name) {
      HostAuth::Paired p; p.idHex = idh; p.name = name;
      for (size_t i = 0; i < 32; i++) p.key[i] = uint8_t(std::stoi(key.substr(2 * i, 2), nullptr, 16));
      list.push_back(p);
    }
    auth.set_paired(list);
    auth.on_paired_changed = [&auth, pairFile] {
      std::ofstream out(pairFile);
      for (const auto& p : auth.paired()) out << p.idHex << " " << to_hex_str(p.key.data(), 32) << " " << p.name << "\n";
    };
  }
  std::unique_ptr<TcpStream> c;
  if (const char* to = std::getenv("DK_CALL")) {  // "ip:port": the PC searches for the phone there and calls it
    std::string a = to;
    std::string ip = a.substr(0, a.find(':'));
    uint16_t port = uint16_t(std::atoi(a.c_str() + a.find(':') + 1));
    PhoneInfo phone;
    for (int i = 0; i < 100 && !identify_phone(ip, port, 300, &phone); i++) sleep_ms(100);
    if (!phone.id.empty()) {
      std::printf("PHONE %s\n", phone.name.c_str());
      c = call_phone(ip, port, id_hex(me.id), me.name);
    }
    std::fflush(stdout);
  }
  for (int i = 0; i < 240 && !c; i++) {
    c = l.accept(250);
    std::lock_guard<std::mutex> g(pulledMu);
    if (!c && pulled) { c = std::move(pulled); std::printf("CONNECTED_BACK\n"); }
  }
  if (!c) return 3;
  c->set_timeouts(20000, 20000);
  SecureChannel ch(*c);
  HandshakeOut hs;
  if (!handshake_host(*c, me, ch, &hs)) { std::printf("RESULT handshake failed\n"); return 4; }
  std::string who;
  if (!host_authenticate(ch, auth, hs, c->peer_ip, me.name, &who)) { std::printf("RESULT login failed\n"); return 5; }
  std::printf("LOGIN %s\n", who.c_str());
  std::fflush(stdout);
  SynthSource src(W, H);
  RecordingSink sink;
  HostSession sess(ch, src, sink, SessionSettings());
  sess.on_abort = [&] { c->abort(); };
  sess.on_phone_frame = [](const uint8_t* d, size_t n, int, int) {  // mirror mode: say what arrived
    std::vector<uint8_t> px;
    int w = 0, h = 0;
    if (!decode_phone_jpeg(d, n, &px, &w, &h)) { std::printf("PHONE_FRAME bad\n"); return; }
    auto at = [&](int x, int y) { return px.data() + (size_t(y) * size_t(w) + size_t(x)) * 4; };
    const uint8_t *l = at(w / 4, h / 2), *r = at(3 * w / 4, h / 2);
    std::printf("PHONE_FRAME %dx%d left %s right %s\n", w, h, l[2] > 180 && l[0] < 80 ? "red" : "?", r[0] > 180 && r[2] < 80 ? "blue" : "?");
    std::fflush(stdout);
  };
  sess.run();
  for (const auto& e : sink.events()) std::printf("EVENT %s\n", e.c_str());
  std::printf("RESULT done frames=%llu\n", (unsigned long long)sess.stats().frames);
  return 0;
}
