#include "ld_net.h"

#include <chrono>
#include <cstdio>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
typedef int socklen_compat;
static inline int sock_close(uintptr_t s) { return closesocket(SOCKET(s)); }
static inline int sock_err() { return WSAGetLastError(); }
#define LD_WOULDBLOCK (WSAEWOULDBLOCK)
#define LD_INTR (WSAEINTR)
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
typedef socklen_t socklen_compat;
static inline int sock_close(uintptr_t s) { return ::close(int(s)); }
static inline int sock_err() { return errno; }
#define LD_WOULDBLOCK (EWOULDBLOCK)
#define LD_INTR (EINTR)
#endif

namespace ld {

static const uintptr_t kBad = ~uintptr_t(0);
#ifdef _WIN32
#define SOCK(s) (SOCKET(s))
#else
#define SOCK(s) (int(s))
#endif

int64_t now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool net_init() {
#ifdef _WIN32
  static bool done = false;
  static bool ok = false;
  if (!done) {
    WSADATA d;
    ok = WSAStartup(MAKEWORD(2, 2), &d) == 0;
    done = true;
  }
  return ok;
#else
  return true;
#endif
}

// ================================================================== interfaces
std::vector<LocalAddr> local_ipv4_addresses() {
  std::vector<LocalAddr> out;
  auto add = [&](uint32_t ipNet, uint32_t maskNet) {
    in_addr a, b;
    a.s_addr = ipNet;
    b.s_addr = (ipNet & maskNet) | ~maskNet;
    char sa[INET_ADDRSTRLEN], sb[INET_ADDRSTRLEN];
    if (!inet_ntop(AF_INET, &a, sa, sizeof sa) || !inet_ntop(AF_INET, &b, sb, sizeof sb)) return;
    if (std::string(sa).rfind("127.", 0) == 0 || std::string(sa).rfind("169.254.", 0) == 0) return;
    out.push_back({sa, sb});
  };
#ifdef _WIN32
  ULONG len = 15000;
  std::vector<uint8_t> buf(len);
  ULONG rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
                                  reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()), &len);
  if (rc == ERROR_BUFFER_OVERFLOW) {
    buf.resize(len);
    rc = GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, nullptr,
                              reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()), &len);
  }
  if (rc != NO_ERROR) return out;
  for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buf.data()); a; a = a->Next) {
    if (a->OperStatus != IfOperStatusUp || a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
    for (auto* u = a->FirstUnicastAddress; u; u = u->Next) {
      if (!u->Address.lpSockaddr || u->Address.lpSockaddr->sa_family != AF_INET) continue;
      uint32_t ip = reinterpret_cast<sockaddr_in*>(u->Address.lpSockaddr)->sin_addr.s_addr;
      ULONG prefix = u->OnLinkPrefixLength;
      if (prefix == 0 || prefix > 32) continue;
      uint32_t mask = htonl(prefix == 32 ? 0xFFFFFFFFu : ~(0xFFFFFFFFu >> prefix));
      add(ip, mask);
    }
  }
#else
  ifaddrs* ifs = nullptr;
  if (getifaddrs(&ifs) != 0) return out;
  for (ifaddrs* i = ifs; i; i = i->ifa_next) {
    if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !i->ifa_netmask) continue;
    if (!(i->ifa_flags & IFF_UP) || (i->ifa_flags & IFF_LOOPBACK)) continue;
    add(reinterpret_cast<sockaddr_in*>(i->ifa_addr)->sin_addr.s_addr, reinterpret_cast<sockaddr_in*>(i->ifa_netmask)->sin_addr.s_addr);
  }
  freeifaddrs(ifs);
#endif
  return out;
}

// ================================================================== TCP
TcpStream::TcpStream(uintptr_t sock, const std::string& peerIp) : peer_ip(peerIp), s_(sock) {
  int one = 1, buf = 1 << 20;
  setsockopt(SOCK(s_), IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one), sizeof one);
  setsockopt(SOCK(s_), SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&buf), sizeof buf);
  setsockopt(SOCK(s_), SOL_SOCKET, SO_SNDBUF, reinterpret_cast<const char*>(&buf), sizeof buf);
}

TcpStream::~TcpStream() {
  if (s_ != kBad) sock_close(s_);
}

void TcpStream::set_timeouts(int recvMs, int sendMs) {
#ifdef _WIN32
  DWORD r = DWORD(recvMs), w = DWORD(sendMs);
  setsockopt(SOCK(s_), SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&r), sizeof r);
  setsockopt(SOCK(s_), SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&w), sizeof w);
#else
  timeval r{recvMs / 1000, (recvMs % 1000) * 1000}, w{sendMs / 1000, (sendMs % 1000) * 1000};
  setsockopt(SOCK(s_), SOL_SOCKET, SO_RCVTIMEO, &r, sizeof r);
  setsockopt(SOCK(s_), SOL_SOCKET, SO_SNDTIMEO, &w, sizeof w);
#endif
}

void TcpStream::abort() {
#ifdef _WIN32
  shutdown(SOCK(s_), SD_BOTH);
#else
  shutdown(SOCK(s_), SHUT_RDWR);
#endif
}

bool TcpStream::read_exact(void* buf, size_t n) {
  char* p = static_cast<char*>(buf);
  while (n > 0) {
    int got = recv(SOCK(s_), p, int(n > (1u << 30) ? (1u << 30) : n), 0);
    if (got > 0) {
      p += got;
      n -= size_t(got);
    } else if (got == 0) {
      return false;
    } else if (sock_err() != LD_INTR) {
      return false;
    }
  }
  return true;
}

bool TcpStream::write_all(const void* buf, size_t n) {
  const char* p = static_cast<const char*>(buf);
  while (n > 0) {
#ifdef MSG_NOSIGNAL
    int flags = MSG_NOSIGNAL;
#else
    int flags = 0;
#endif
    int sent = send(SOCK(s_), p, int(n > (1u << 30) ? (1u << 30) : n), flags);
    if (sent > 0) {
      p += sent;
      n -= size_t(sent);
    } else if (sent < 0 && sock_err() != LD_INTR) {
      return false;
    } else if (sent == 0) {
      return false;
    }
  }
  return true;
}

bool TcpListener::open(uint16_t port) {
  close();
  net_init();
  uintptr_t s = uintptr_t(socket(AF_INET, SOCK_STREAM, 0));
  if (s == kBad) return false;
  int one = 1;
#ifndef _WIN32
  setsockopt(SOCK(s), SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);  // (on Windows it would allow port stealing)
#endif
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_ANY);
  a.sin_port = htons(port);
  if (bind(SOCK(s), reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 || listen(SOCK(s), 16) != 0) {
    sock_close(s);
    return false;
  }
  socklen_compat len = sizeof a;
  getsockname(SOCK(s), reinterpret_cast<sockaddr*>(&a), &len);
  port_ = ntohs(a.sin_port);
  s_ = s;
  (void)one;
  return true;
}

std::unique_ptr<TcpStream> TcpListener::accept(int timeoutMs) {
  if (s_ == kBad) return nullptr;
  fd_set rd;
  FD_ZERO(&rd);
  FD_SET(SOCK(s_), &rd);
  timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
  if (select(int(SOCK(s_)) + 1, &rd, nullptr, nullptr, &tv) <= 0) return nullptr;
  sockaddr_in peer{};
  socklen_compat len = sizeof peer;
  uintptr_t c = uintptr_t(::accept(SOCK(s_), reinterpret_cast<sockaddr*>(&peer), &len));
  if (c == kBad) return nullptr;
  char ip[INET_ADDRSTRLEN] = "";
  inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof ip);
  return std::unique_ptr<TcpStream>(new TcpStream(c, ip));
}

void TcpListener::close() {
  if (s_ != kBad) sock_close(s_);
  s_ = kBad;
}

std::unique_ptr<TcpStream> tcp_connect(const std::string& host, uint16_t port, int timeoutMs, std::string* error) {
  net_init();
  addrinfo hints{}, *res = nullptr;
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res) {
    if (error) *error = "address";
    return nullptr;
  }
  uintptr_t s = uintptr_t(socket(AF_INET, SOCK_STREAM, 0));
  if (s == kBad) {
    freeaddrinfo(res);
    if (error) *error = "socket";
    return nullptr;
  }
  // connect with a time limit: non-blocking connect + select
#ifdef _WIN32
  u_long nb = 1;
  ioctlsocket(SOCK(s), FIONBIO, &nb);
#else
  fcntl(SOCK(s), F_SETFL, fcntl(SOCK(s), F_GETFL, 0) | O_NONBLOCK);
#endif
  int rc = connect(SOCK(s), res->ai_addr, socklen_compat(res->ai_addrlen));
  sockaddr_in peer = *reinterpret_cast<sockaddr_in*>(res->ai_addr);
  freeaddrinfo(res);
  bool ok = rc == 0;
  if (!ok) {
    int e = sock_err();
#ifdef _WIN32
    bool pending = e == WSAEWOULDBLOCK;
#else
    bool pending = e == EINPROGRESS;
#endif
    if (pending) {
      fd_set wr, ex;
      FD_ZERO(&wr);
      FD_ZERO(&ex);
      FD_SET(SOCK(s), &wr);
      FD_SET(SOCK(s), &ex);
      timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
      if (select(int(SOCK(s)) + 1, nullptr, &wr, &ex, &tv) > 0 && FD_ISSET(SOCK(s), &wr)) {
        int soerr = 0;
        socklen_compat l = sizeof soerr;
        getsockopt(SOCK(s), SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soerr), &l);
        ok = soerr == 0;
      }
    }
  }
  if (!ok) {
    sock_close(s);
    if (error) *error = "connect";
    return nullptr;
  }
#ifdef _WIN32
  nb = 0;
  ioctlsocket(SOCK(s), FIONBIO, &nb);
#else
  fcntl(SOCK(s), F_SETFL, fcntl(SOCK(s), F_GETFL, 0) & ~O_NONBLOCK);
#endif
  char ip[INET_ADDRSTRLEN] = "";
  inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof ip);
  return std::unique_ptr<TcpStream>(new TcpStream(s, ip));
}

bool udp_send(const std::string& host, uint16_t port, const std::string& data) {
  net_init();
  uintptr_t s = uintptr_t(socket(AF_INET, SOCK_DGRAM, 0));
  if (s == kBad) return false;
  int one = 1;
  setsockopt(SOCK(s), SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&one), sizeof one);
  sockaddr_in to{};
  to.sin_family = AF_INET;
  to.sin_port = htons(port);
  bool ok = inet_pton(AF_INET, host.c_str(), &to.sin_addr) == 1 &&
            sendto(SOCK(s), data.data(), int(data.size()), 0, reinterpret_cast<sockaddr*>(&to), sizeof to) == int(data.size());
  sock_close(s);
  return ok;
}

// ================================================================== discovery
Discovery::Discovery(uint16_t discoveryPort, std::vector<std::string> extraTargets)
    : dport_(discoveryPort), extra_(std::move(extraTargets)) {}

bool Discovery::start(const DeviceInfo& self, uint16_t tcpPort, std::function<void()> onChange) {
  stop();
  net_init();
  self_ = self;
  tcpPort_ = tcpPort;
  onChange_ = std::move(onChange);
  uintptr_t s = uintptr_t(socket(AF_INET, SOCK_DGRAM, 0));
  if (s == kBad) return false;
  int one = 1;
  setsockopt(SOCK(s), SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&one), sizeof one);
  setsockopt(SOCK(s), SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&one), sizeof one);
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_ANY);
  a.sin_port = htons(dport_);
  if (bind(SOCK(s), reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
    sock_close(s);
    return false;
  }
  sock_ = s;
  stop_ = false;
  th_ = std::thread([this] { run(); });
  return true;
}

void Discovery::stop() {
  stop_ = true;
  if (th_.joinable()) th_.join();
  if (sock_ != kBad) sock_close(sock_);
  sock_ = kBad;
}

void Discovery::update_self(const DeviceInfo& self) {
  std::lock_guard<std::mutex> g(mu_);
  self_ = self;
}

std::vector<Peer> Discovery::peers() {
  std::lock_guard<std::mutex> g(mu_);
  std::vector<Peer> out;
  int64_t t = now_ms();
  for (auto it = seen_.begin(); it != seen_.end();) {
    if (t - it->second.lastMs > 7000) it = seen_.erase(it);
    else { out.push_back(it->second.peer); ++it; }
  }
  return out;
}

void Discovery::run() {
  int64_t nextAnnounce = 0;
  int burst = 0;
  while (!stop_) {
    int64_t t = now_ms();
    if (t >= nextAnnounce) {
      DeviceInfo me;
      {
        std::lock_guard<std::mutex> g(mu_);
        me = self_;
      }
      std::string msg = make_discovery(me, tcpPort_);
      std::vector<std::string> targets;
      for (const auto& l : local_ipv4_addresses()) targets.push_back(l.broadcast + ":" + std::to_string(dport_));
      targets.push_back("255.255.255.255:" + std::to_string(dport_));
      for (const auto& e : extra_) targets.push_back(e);
      for (const auto& tg : targets) {
        size_t colon = tg.rfind(':');
        sockaddr_in to{};
        to.sin_family = AF_INET;
        to.sin_port = htons(uint16_t(std::stoi(tg.substr(colon + 1))));
        if (inet_pton(AF_INET, tg.substr(0, colon).c_str(), &to.sin_addr) == 1)
          sendto(SOCK(sock_), msg.data(), int(msg.size()), 0, reinterpret_cast<sockaddr*>(&to), sizeof to);
      }
      burst++;
      nextAnnounce = t + (burst < 3 ? 300 : 2000);  // a quick burst at start, then every 2 s
    }
    fd_set rd;
    FD_ZERO(&rd);
    FD_SET(SOCK(sock_), &rd);
    timeval tv{0, 100 * 1000};
    if (select(int(SOCK(sock_)) + 1, &rd, nullptr, nullptr, &tv) > 0) {
      char buf[512];
      sockaddr_in from{};
      socklen_compat fl = sizeof from;
      int n = recvfrom(SOCK(sock_), buf, sizeof buf - 1, 0, reinterpret_cast<sockaddr*>(&from), &fl);
      if (n > 0 && n > 7 && std::memcmp(buf, "LDRP1P|", 7) == 0) {
        std::array<uint8_t, 16> pid;
        uint16_t pport = 0;
        uint64_t token = 0;
        if (parse_pull(std::string(buf, size_t(n)), &pid, &pport, &token) && onPull_) {
          bool mine;
          {
            std::lock_guard<std::mutex> g(mu_);
            mine = pid == self_.id;
          }
          char ip[INET_ADDRSTRLEN] = "";
          inet_ntop(AF_INET, &from.sin_addr, ip, sizeof ip);
          if (!mine) onPull_(ip, pport, token);
        }
      } else if (n > 0) {
        DeviceInfo d;
        uint16_t port = 0;
        bool isReply = false;
        if (parse_discovery(std::string(buf, size_t(n)), &d, &port, &isReply)) {
          bool mine;
          {
            std::lock_guard<std::mutex> g(mu_);
            mine = d.id == self_.id;
          }
          if (!mine) {
            char ip[INET_ADDRSTRLEN] = "";
            inet_ntop(AF_INET, &from.sin_addr, ip, sizeof ip);
            bool changed = false;
            {
              std::lock_guard<std::mutex> g(mu_);
              std::string key = to_hex(d.id.data(), 16);
              auto it = seen_.find(key);
              changed = it == seen_.end() || it->second.peer.ip != ip || it->second.peer.dev.name != d.name || it->second.peer.port != port;
              Seen& sn = seen_[key];
              sn.peer.dev = d;
              sn.peer.ip = ip;
              sn.peer.port = port;
              sn.lastMs = now_ms();
            }
            if (changed && onChange_) onChange_();
            // A broadcast may reach only one of the two devices (router / phone filtering). A direct answer to the
            // sender nearly always gets through, so the announcing device finds us too.
            if (!isReply) {
              std::string who = std::string(ip) + ":" + std::to_string(ntohs(from.sin_port));
              bool answer = false;
              DeviceInfo me;
              int64_t t = now_ms();
              {
                std::lock_guard<std::mutex> g(mu_);
                auto it = lastReply_.find(who);
                if (it == lastReply_.end() || t - it->second > 1500) {
                  lastReply_[who] = t;
                  answer = true;
                  me = self_;
                }
                if (lastReply_.size() > 256) lastReply_.clear();
              }
              if (answer) {
                std::string msg = make_discovery(me, tcpPort_, true);
                sendto(SOCK(sock_), msg.data(), int(msg.size()), 0, reinterpret_cast<sockaddr*>(&from), sizeof from);
              }
            }
          }
        }
      }
    }
  }
}

}  // namespace ld
