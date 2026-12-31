// LocalDesk networking: TCP streams, a listener and UDP discovery. Winsock on Windows, BSD sockets elsewhere (tests).
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace dk {

constexpr uint16_t kDiscoveryPort = 47813;
constexpr uint16_t kTcpPort = 47814;
constexpr uint16_t kPhonePort = 47815;  // the phone listens here while its list screen is open

struct Stream {
  virtual ~Stream() {}
  virtual bool read_exact(void* buf, size_t n) = 0;
  virtual bool write_all(const void* buf, size_t n) = 0;
};

bool net_init();  // WSAStartup on Windows, nothing elsewhere
int64_t now_ms();
void sleep_ms(int ms);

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
  void enable_keepalive(int idleSec, int intervalSec);  // notice a peer that vanished without saying goodbye
  std::string peer_ip;

 private:
  uintptr_t s_;
};

class TcpListener {
 public:
  ~TcpListener() { close(); }
  bool open(uint16_t port);                          // 0 = any free port
  std::unique_ptr<TcpStream> accept(int timeoutMs);  // nullptr after the timeout
  void close();
  uint16_t port() const { return port_; }

 private:
  uintptr_t s_ = ~uintptr_t(0);
  uint16_t port_ = 0;
};

std::unique_ptr<TcpStream> tcp_connect(const std::string& host, uint16_t port, int timeoutMs, std::string* error = nullptr);

// Connects to a phone that asked for it (see HostAnnouncer::on_pull) and shows it the token it sent.
std::unique_ptr<TcpStream> pull_connect(const std::string& ip, uint16_t port, const std::string& token);

// ---- the PC calls the phone: works even when nothing from the phone can reach the PC
struct PhoneInfo {
  std::string id, name, ip;
  uint16_t port = kPhonePort;
};
bool identify_phone(const std::string& ip, uint16_t port, int timeoutMs, PhoneInfo* out);  // "is a LocalDesk phone there?"
std::vector<PhoneInfo> scan_for_phones(uint16_t port = kPhonePort, int timeoutMs = 400);    // every address of the local /24 networks
// Connects to the phone and invites it; the caller then waits for the phone's HELLO on the returned connection.
std::unique_ptr<TcpStream> call_phone(const std::string& ip, uint16_t port, const std::string& hostIdHex, const std::string& hostName,
                                      std::string* error = nullptr);

// One UDP datagram to host:port.
bool udp_send(const std::string& host, uint16_t port, const std::string& data);

// The host announces itself ("LDSK1|<id 32 hex>|<tcp port>|W|<name>") every 2 s by broadcast and answers every query
// ("LDSKQ|...") directly (unicast) with the same text but "LDSK1R": the phone finds the PC even when broadcasts are filtered.
class HostAnnouncer {
 public:
  HostAnnouncer(uint16_t discoveryPort = kDiscoveryPort, std::vector<std::string> extraTargets = {});
  ~HostAnnouncer() { stop(); }
  bool start(const std::string& idHex, const std::string& name, uint16_t tcpPort);
  void set_name(const std::string& name);
  void stop();
  // A phone whose connection does not get through (firewall, antivirus) asks "LDSKP|<id>|<its port>|<token>": then the PC
  // connects to the phone. Called with the address the request came from. Set before start(); runs on the announcer thread.
  std::function<void(const std::string& ip, uint16_t port, const std::string& token)> on_pull;
  // a phone made itself known ("LDSKQ" question or "LDSKH" answer to our announcement). Runs on the announcer thread.
  std::function<void(const PhoneInfo&)> on_phone;

 private:
  void run();
  void pull_request(const std::string& text, const std::string& ip);
  void phone_seen(const std::string& text, const std::string& ip);
  std::string line(bool reply);
  std::map<std::string, int64_t> pulls_;  // token -> time of the last attempt
  uint16_t dport_;
  std::vector<std::string> extra_;
  std::string id_, name_;
  uint16_t tcpPort_ = kTcpPort;
  std::mutex mu_;
  std::thread th_;
  std::atomic<bool> stop_{false};
  uintptr_t sock_ = ~uintptr_t(0);
};

}  // namespace dk
