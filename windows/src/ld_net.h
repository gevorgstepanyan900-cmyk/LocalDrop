// LocalDrop networking: TCP streams, a listener and UDP discovery. Winsock on Windows, BSD sockets elsewhere (tests).
#pragma once
#include <atomic>
#include <map>
#include <mutex>
#include <thread>

#include "ld_core.h"

namespace ld {

bool net_init();  // WSAStartup on Windows, nothing elsewhere

struct LocalAddr {
  std::string ip;         // "192.168.1.20"
  std::string broadcast;  // "192.168.1.255"
};
std::vector<LocalAddr> local_ipv4_addresses();  // up, non-loopback interfaces

class TcpStream : public Stream {
 public:
  explicit TcpStream(uintptr_t sock, const std::string& peerIp = std::string());
  ~TcpStream() override;
  bool read_exact(void* buf, size_t n) override;
  bool write_all(const void* buf, size_t n) override;
  void set_timeouts(int recvMs, int sendMs);  // 0 = wait forever
  void abort();                               // wakes up a blocked read/write from another thread
  std::string peer_ip;

 private:
  uintptr_t s_;
};

class TcpListener {
 public:
  ~TcpListener() { close(); }
  bool open(uint16_t port);                              // 0 = any free port
  std::unique_ptr<TcpStream> accept(int timeoutMs);      // nullptr after the timeout
  void close();
  uint16_t port() const { return port_; }

 private:
  uintptr_t s_ = ~uintptr_t(0);
  uint16_t port_ = 0;
};

std::unique_ptr<TcpStream> tcp_connect(const std::string& host, uint16_t port, int timeoutMs, std::string* error = nullptr);

struct Peer {
  DeviceInfo dev;
  std::string ip;
  uint16_t port = kDefaultTcpPort;
};

// Announces this device and listens for the others. `extraTargets` ("ip:port") are for tests only.
class Discovery {
 public:
  Discovery(uint16_t discoveryPort = kDiscoveryPort, std::vector<std::string> extraTargets = {});
  ~Discovery() { stop(); }
  bool start(const DeviceInfo& self, uint16_t tcpPort, std::function<void()> onChange);
  void stop();
  void update_self(const DeviceInfo& self);
  std::vector<Peer> peers();
  // A sender that cannot connect to us asks us to connect back: (its address, its TCP port, token). Called on the discovery thread.
  void set_on_pull(std::function<void(const std::string&, uint16_t, uint64_t)> f) { onPull_ = std::move(f); }

 private:
  void run();
  struct Seen {
    Peer peer;
    int64_t lastMs = 0;
  };
  uint16_t dport_;
  std::vector<std::string> extra_;
  DeviceInfo self_;
  uint16_t tcpPort_ = kDefaultTcpPort;
  std::function<void()> onChange_;
  std::function<void(const std::string&, uint16_t, uint64_t)> onPull_;
  std::mutex mu_;
  std::map<std::string, Seen> seen_;
  std::map<std::string, int64_t> lastReply_;  // "ip:port" -> when we last answered it (no storms)
  std::thread th_;
  std::atomic<bool> stop_{false};
  uintptr_t sock_ = ~uintptr_t(0);
};

int64_t now_ms();

// One UDP datagram to host:port (used by the tests and by the "connect back" request).
bool udp_send(const std::string& host, uint16_t port, const std::string& data);

}  // namespace ld
