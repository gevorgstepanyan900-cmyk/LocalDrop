// LocalDrop command line tool: used by the automated tests (also to check Windows <-> Android compatibility).
//   ld_cli recv <port> <folder> [accept|decline]      receive one transfer
//   ld_cli send <host> <port> <path>...                send files / folders
//   ld_cli pull <host> <port> <token-hex16> <folder>   connect to a sender that asked us to connect back, then receive
//   ld_cli vectors paths|names <file>                  print the expected results for the shared test vectors (one per line)
#include <cstdio>
#include <cstdlib>
#include <fstream>

#include "ld_fs.h"
#include "ld_net.h"

using namespace ld;

struct CliProgress : Progress {
  void on_progress(uint64_t d, uint64_t t, const std::string&) override { done = d; total = t; }
  bool cancelled() override { return false; }
  uint64_t done = 0, total = 0;
};

static DeviceInfo self_dev(const char* name) {
  DeviceInfo d;
  for (size_t i = 0; i < 16; i++) d.id[i] = uint8_t(0xC0 + i);
  d.name = name;
  d.platform = P_LINUX;
  return d;
}

int main(int argc, char** argv) {
  net_init();
  if (argc >= 4 && std::string(argv[1]) == "vectors") {
    std::ifstream in(argv[3], std::ios::binary);
    std::string line;
    bool paths = std::string(argv[2]) == "paths";
    while (std::getline(in, line)) {
      if (paths) {
        std::vector<std::string> c;
        if (!safe_path(line, &c)) { std::printf("REJECT\n"); continue; }
        std::string j;
        for (size_t i = 0; i < c.size(); i++) j += (i ? "/" : "") + c[i];
        std::printf("%s\n", j.c_str());
      } else {
        std::printf("%s\n", clean_name(line).c_str());
      }
    }
    return 0;
  }
  if (argc >= 4 && std::string(argv[1]) == "recv") {
    TcpListener l;
    if (!l.open(uint16_t(std::atoi(argv[2])))) { std::fprintf(stderr, "cannot listen\n"); return 2; }
    std::printf("LISTENING\n");
    std::fflush(stdout);
    std::unique_ptr<TcpStream> c;
    for (int i = 0; i < 120 && !c; i++) c = l.accept(500);
    if (!c) { std::fprintf(stderr, "nobody connected\n"); return 3; }
    c->set_timeouts(30000, 30000);
    bool accept = !(argc >= 5 && std::string(argv[4]) == "decline");
    auto sink = make_disk_sink(argv[3]);
    CliProgress pr;
    Incoming in;
    Result r = receive_transfer(*c, self_dev("cli-receiver"), [&](const Incoming& i) {
      std::printf("OFFER from=%s files=%zu bytes=%llu\n", i.peer.name.c_str(), i.fileCount, (unsigned long long)i.totalBytes);
      return accept;
    }, *sink, pr, &in);
    std::printf("RESULT %s bytes=%llu\n", result_name(r), (unsigned long long)pr.done);
    return r == Result::Ok ? 0 : 1;
  }
  if (argc >= 6 && std::string(argv[1]) == "pull") {
    auto c = tcp_connect(argv[2], uint16_t(std::atoi(argv[3])), 5000);
    if (!c) { std::fprintf(stderr, "cannot connect\n"); return 2; }
    c->set_timeouts(30000, 30000);
    uint8_t t[8];
    if (!from_hex(argv[4], t, 8)) { std::fprintf(stderr, "bad token\n"); return 64; }
    send_message(*c, M_PULL, std::vector<uint8_t>(t, t + 8));
    auto sink = make_disk_sink(argv[5]);
    CliProgress pr;
    Result r = receive_transfer(*c, self_dev("cli-puller"), [&](const Incoming& i) {
      std::printf("OFFER from=%s files=%zu bytes=%llu\n", i.peer.name.c_str(), i.fileCount, (unsigned long long)i.totalBytes);
      return true;
    }, *sink, pr);
    std::printf("RESULT %s bytes=%llu\n", result_name(r), (unsigned long long)pr.done);
    return r == Result::Ok ? 0 : 1;
  }
  if (argc >= 5 && std::string(argv[1]) == "send") {
    std::string err;
    auto c = tcp_connect(argv[2], uint16_t(std::atoi(argv[3])), 5000, &err);
    if (!c) { std::fprintf(stderr, "cannot connect: %s\n", err.c_str()); return 2; }
    c->set_timeouts(30000, 30000);
    std::vector<std::string> paths;
    for (int i = 4; i < argc; i++) paths.push_back(argv[i]);
    SendPlan plan = build_send_plan(paths);
    auto src = make_disk_source(plan);
    CliProgress pr;
    DeviceInfo peer;
    uint8_t why = 0;
    Result r = send_transfer(*c, self_dev("cli-sender"), plan.entries, *src, pr, &peer, &why);
    std::printf("RESULT %s bytes=%llu peer=%s\n", result_name(r), (unsigned long long)pr.done, peer.name.c_str());
    return r == Result::Ok ? 0 : 1;
  }
  std::fprintf(stderr, "usage: ld_cli recv <port> <folder> [accept|decline] | send <host> <port> <path>...\n");
  return 64;
}
