// LocalDrop core: bytes, paths, protocol messages, discovery. Portable C++17 (Windows 7+, Linux for tests).
#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace ld {

constexpr uint16_t kDiscoveryPort = 47811;
constexpr uint16_t kDefaultTcpPort = 47812;
constexpr uint8_t kVersion = 1;
constexpr size_t kChunk = 256 * 1024;
constexpr uint32_t kMaxControl = 128u * 1024 * 1024;
constexpr size_t kMaxEntries = 1000000;

// M_PULL: first message of a connection that the RECEIVER opened ("connect back", payload = token:u64); the side that
// accepted the connection then acts as the sender.
enum MsgType : uint8_t { M_HELLO = 1, M_HELLO_ACK = 2, M_OFFER = 3, M_ACCEPT = 4, M_REJECT = 5, M_DONE = 6, M_PULL = 7 };
enum Platform : uint8_t { P_WINDOWS = 'W', P_ANDROID = 'A', P_LINUX = 'L' };
enum RejectReason : uint8_t { R_DECLINED = 0, R_BUSY = 1, R_BAD_REQUEST = 2, R_NO_SPACE = 3, R_VERSION = 4 };
enum DoneStatus : uint8_t { D_OK = 0, D_IO_ERROR = 1, D_CHECKSUM = 2, D_PROTOCOL = 3 };

// ---------------------------------------------------------------- bytes
class Writer {
 public:
  void u8(uint8_t v) { b.push_back(v); }
  void u16(uint16_t v) { u8(uint8_t(v >> 8)); u8(uint8_t(v & 0xFF)); }
  void u32(uint32_t v) { u16(uint16_t(v >> 16)); u16(uint16_t(v & 0xFFFF)); }
  void u64(uint64_t v) { u32(uint32_t(v >> 32)); u32(uint32_t(v & 0xFFFFFFFFu)); }
  void i64(int64_t v) { u64(uint64_t(v)); }
  void raw(const void* p, size_t n) { auto* c = static_cast<const uint8_t*>(p); b.insert(b.end(), c, c + n); }
  void str(const std::string& s) {
    size_t n = s.size() > 65535 ? 65535 : s.size();
    u16(uint16_t(n));
    raw(s.data(), n);
  }
  std::vector<uint8_t> b;
};

class Reader {
 public:
  Reader(const uint8_t* p, size_t n) : p_(p), e_(p + n) {}
  uint8_t u8() { if (p_ >= e_) { ok = false; return 0; } return *p_++; }
  uint16_t u16() { uint16_t h = u8(); return uint16_t(h << 8 | u8()); }
  uint32_t u32() { uint32_t h = u16(); return h << 16 | u16(); }
  uint64_t u64() { uint64_t h = u32(); return h << 32 | u32(); }
  int64_t i64() { return int64_t(u64()); }
  bool raw(void* out, size_t n) {
    if (size_t(e_ - p_) < n) { ok = false; return false; }
    std::memcpy(out, p_, n);
    p_ += n;
    return true;
  }
  std::string str() {
    uint16_t n = u16();
    if (size_t(e_ - p_) < n) { ok = false; return {}; }
    std::string s(reinterpret_cast<const char*>(p_), n);
    p_ += n;
    return s;
  }
  size_t left() const { return size_t(e_ - p_); }
  bool ok = true;

 private:
  const uint8_t* p_;
  const uint8_t* e_;
};

uint32_t crc32_update(uint32_t crc, const void* data, size_t n);  // zlib compatible, start with 0
std::string to_hex(const uint8_t* p, size_t n);
bool from_hex(const std::string& s, uint8_t* out, size_t n);

// ---------------------------------------------------------------- paths (see PROTOCOL.md, "Safety rules")
std::string sanitize_component(const std::string& in);
// wire path ("a/b/c.txt") -> safe components, or false when it is unsafe (absolute, "..", empty component ...)
bool safe_path(const std::string& wire, std::vector<std::string>* comps);

// ---------------------------------------------------------------- protocol
struct DeviceInfo {
  std::array<uint8_t, 16> id{};
  std::string name;
  uint8_t platform = P_LINUX;
};
struct Entry {
  bool isDir = false;
  std::string path;  // wire path
  uint64_t size = 0;
  int64_t mtimeMs = 0;
};
struct Incoming {
  DeviceInfo peer;
  std::vector<Entry> entries;
  uint64_t totalBytes = 0;
  uint64_t transferId = 0;
  size_t fileCount = 0;
};

std::vector<uint8_t> encode_hello(const DeviceInfo& d);
bool decode_hello(const std::vector<uint8_t>& payload, DeviceInfo* d);
std::vector<uint8_t> encode_offer(uint64_t transferId, const std::vector<Entry>& entries);
// also checks the safety of every path and the sum of the sizes
bool decode_offer(const std::vector<uint8_t>& payload, uint64_t* transferId, std::vector<Entry>* entries, uint64_t* total);

// discovery line: "LDRP1|id|port|platform|name" (announcement, broadcast) or "LDRP1R|..." (a direct reply to an announcement)
std::string make_discovery(const DeviceInfo& d, uint16_t tcpPort, bool reply = false);
bool parse_discovery(const std::string& line, DeviceInfo* d, uint16_t* tcpPort, bool* reply = nullptr);
std::string clean_name(const std::string& name);

// "LDRP1P|<id>|<tcp port>|<token>": a sender that cannot reach us asks us to connect back to it
std::string make_pull(const std::array<uint8_t, 16>& id, uint16_t tcpPort, uint64_t token);
bool parse_pull(const std::string& line, std::array<uint8_t, 16>* id, uint16_t* tcpPort, uint64_t* token);

// ---------------------------------------------------------------- transfer engine (platform independent)
struct Stream {
  virtual ~Stream() {}
  virtual bool read_exact(void* buf, size_t n) = 0;
  virtual bool write_all(const void* buf, size_t n) = 0;
};
struct FileReader {
  virtual ~FileReader() {}
  virtual size_t read(void* buf, size_t n) = 0;  // 0 = end or error
};
struct FileWriter {
  virtual ~FileWriter() {}
  virtual bool write(const void* buf, size_t n) = 0;
  virtual bool finish(int64_t mtimeMs) = 0;
  virtual void discard() = 0;
};
struct Source {  // what is sent
  virtual ~Source() {}
  virtual std::unique_ptr<FileReader> open(size_t entryIndex) = 0;
};
struct Sink {  // where it is received (wire paths are already checked; the sink makes them safe + unique)
  virtual ~Sink() {}
  virtual bool make_dir(const std::string& wirePath) = 0;
  virtual std::unique_ptr<FileWriter> create_file(const std::string& wirePath) = 0;
};
struct Progress {
  virtual ~Progress() {}
  virtual void on_progress(uint64_t done, uint64_t total, const std::string& current) = 0;
  virtual bool cancelled() = 0;
};

enum class Result { Ok, Rejected, Cancelled, IoError, ProtocolError, ChecksumError };
const char* result_name(Result r);

bool send_message(Stream& s, uint8_t type, const std::vector<uint8_t>& payload);
bool recv_message(Stream& s, uint8_t* type, std::vector<uint8_t>* payload);

// Sender: HELLO, OFFER, wait for ACCEPT, data, DONE. `peer` / `reason` are optional outputs.
Result send_transfer(Stream& s, const DeviceInfo& self, const std::vector<Entry>& entries, Source& src, Progress& pr,
                     DeviceInfo* peer = nullptr, uint8_t* reason = nullptr);
// Receiver: answers HELLO, reads the OFFER, asks `ask`, receives the data, answers DONE.
Result receive_transfer(Stream& s, const DeviceInfo& self, const std::function<bool(const Incoming&)>& ask, Sink& sink,
                        Progress& pr, Incoming* info = nullptr);

}  // namespace ld
