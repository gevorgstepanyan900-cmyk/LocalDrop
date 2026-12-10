#include "ld_core.h"

#include <algorithm>
#include <cctype>
#include <chrono>

namespace ld {

// ================================================================== CRC-32 (zlib compatible, slicing-by-8)
namespace {
struct CrcTables {
  uint32_t t[8][256];
  CrcTables() {
    for (uint32_t i = 0; i < 256; i++) {
      uint32_t c = i;
      for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      t[0][i] = c;
    }
    for (uint32_t i = 0; i < 256; i++) {
      uint32_t c = t[0][i];
      for (int k = 1; k < 8; k++) {
        c = t[0][c & 0xFF] ^ (c >> 8);
        t[k][i] = c;
      }
    }
  }
};
const CrcTables& tables() {
  static const CrcTables inst;
  return inst;
}
}  // namespace

uint32_t crc32_update(uint32_t crc, const void* data, size_t n) {
  const uint32_t(*T)[256] = tables().t;
  const uint8_t* p = static_cast<const uint8_t*>(data);
  crc = ~crc;
  while (n >= 8) {
    uint32_t a = uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    uint32_t b = uint32_t(p[4]) | uint32_t(p[5]) << 8 | uint32_t(p[6]) << 16 | uint32_t(p[7]) << 24;
    a ^= crc;
    crc = T[7][a & 0xFF] ^ T[6][(a >> 8) & 0xFF] ^ T[5][(a >> 16) & 0xFF] ^ T[4][a >> 24] ^ T[3][b & 0xFF] ^
          T[2][(b >> 8) & 0xFF] ^ T[1][(b >> 16) & 0xFF] ^ T[0][b >> 24];
    p += 8;
    n -= 8;
  }
  while (n--) crc = T[0][(crc ^ *p++) & 0xFF] ^ (crc >> 8);
  return ~crc;
}

std::string to_hex(const uint8_t* p, size_t n) {
  static const char* d = "0123456789abcdef";
  std::string s;
  s.reserve(n * 2);
  for (size_t i = 0; i < n; i++) {
    s += d[p[i] >> 4];
    s += d[p[i] & 15];
  }
  return s;
}

bool from_hex(const std::string& s, uint8_t* out, size_t n) {
  if (s.size() != n * 2) return false;
  auto val = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  for (size_t i = 0; i < n; i++) {
    int h = val(s[2 * i]), l = val(s[2 * i + 1]);
    if (h < 0 || l < 0) return false;
    out[i] = uint8_t(h << 4 | l);
  }
  return true;
}

// ================================================================== paths
std::string sanitize_component(const std::string& in) {
  std::string out;
  out.reserve(in.size());
  for (unsigned char c : in) {
    if (c < 0x20 || c == 0x7F || c == '<' || c == '>' || c == ':' || c == '"' || c == '/' || c == '\\' || c == '|' ||
        c == '?' || c == '*')
      out += '_';
    else
      out += char(c);
  }
  while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
  size_t lead = 0;
  while (lead < out.size() && out[lead] == ' ') lead++;
  out.erase(0, lead);
  if (out.empty()) return "_";
  // reserved Windows device names, with or without an extension (CON, con.txt, COM1 ...)
  std::string base = out.substr(0, out.find('.'));
  while (!base.empty() && base.back() == ' ') base.pop_back();
  for (char& c : base) c = char(std::toupper(static_cast<unsigned char>(c)));
  bool reserved = base == "CON" || base == "PRN" || base == "AUX" || base == "NUL";
  if (!reserved && base.size() == 4 && (base.compare(0, 3, "COM") == 0 || base.compare(0, 3, "LPT") == 0) &&
      base[3] >= '1' && base[3] <= '9')
    reserved = true;
  if (reserved) out = "_" + out;
  if (out.size() > 200) {  // cut at a UTF-8 character boundary
    size_t cut = 200;
    while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) cut--;
    out.resize(cut);
    while (!out.empty() && (out.back() == ' ' || out.back() == '.')) out.pop_back();
    if (out.empty()) out = "_";
  }
  return out;
}

bool safe_path(const std::string& wire, std::vector<std::string>* comps) {
  if (wire.empty() || wire.size() > 1024 || wire[0] == '/') return false;
  if (wire.find('\0') != std::string::npos) return false;
  std::vector<std::string> out;
  size_t start = 0;
  while (true) {
    size_t slash = wire.find('/', start);
    std::string part = wire.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
    if (part.empty() || part == "." || part == "..") return false;
    out.push_back(sanitize_component(part));
    if (slash == std::string::npos) break;
    start = slash + 1;
  }
  if (out.size() > 64) return false;
  if (comps) *comps = std::move(out);
  return true;
}

// ================================================================== protocol messages
std::vector<uint8_t> encode_hello(const DeviceInfo& d) {
  Writer w;
  w.raw("LDRP", 4);
  w.u8(kVersion);
  w.raw(d.id.data(), 16);
  w.u8(d.platform);
  w.str(clean_name(d.name));
  return w.b;
}

bool decode_hello(const std::vector<uint8_t>& payload, DeviceInfo* d) {
  Reader r(payload.data(), payload.size());
  char magic[4] = {0, 0, 0, 0};
  r.raw(magic, 4);
  if (!r.ok || std::memcmp(magic, "LDRP", 4) != 0) return false;
  if (r.u8() != kVersion) return false;
  DeviceInfo x;
  r.raw(x.id.data(), 16);
  x.platform = r.u8();
  x.name = clean_name(r.str());
  if (!r.ok) return false;
  *d = x;
  return true;
}

std::vector<uint8_t> encode_offer(uint64_t transferId, const std::vector<Entry>& entries) {
  Writer w;
  uint64_t total = 0;
  for (const auto& e : entries)
    if (!e.isDir) total += e.size;
  w.u64(transferId);
  w.u32(uint32_t(entries.size()));
  w.u64(total);
  for (const auto& e : entries) {
    w.u8(e.isDir ? 1 : 0);
    w.str(e.path);
    w.u64(e.isDir ? 0 : e.size);
    w.i64(e.mtimeMs);
  }
  return w.b;
}

bool decode_offer(const std::vector<uint8_t>& payload, uint64_t* transferId, std::vector<Entry>* entries,
                  uint64_t* total) {
  Reader r(payload.data(), payload.size());
  uint64_t tid = r.u64();
  uint32_t count = r.u32();
  uint64_t declared = r.u64();
  if (!r.ok || count > kMaxEntries || size_t(count) * 19 > r.left()) return false;
  std::vector<Entry> list;
  list.reserve(count);
  uint64_t sum = 0;
  for (uint32_t i = 0; i < count; i++) {
    Entry e;
    uint8_t kind = r.u8();
    e.path = r.str();
    e.size = r.u64();
    e.mtimeMs = r.i64();
    if (!r.ok || kind > 1) return false;
    e.isDir = kind == 1;
    if (e.isDir && e.size != 0) return false;
    if (!safe_path(e.path, nullptr)) return false;
    if (!e.isDir) {
      if (sum + e.size < sum) return false;  // overflow
      sum += e.size;
    }
    list.push_back(std::move(e));
  }
  if (r.left() != 0 || sum != declared) return false;
  *transferId = tid;
  *entries = std::move(list);
  *total = sum;
  return true;
}

// ================================================================== discovery
std::string clean_name(const std::string& name) {
  std::string out;
  for (unsigned char c : name) out += (c < 0x20 || c == 0x7F || c == '|') ? '_' : char(c);
  size_t a = out.find_first_not_of(' ');
  size_t b = out.find_last_not_of(' ');
  out = (a == std::string::npos) ? std::string() : out.substr(a, b - a + 1);
  if (out.size() > 64) {
    size_t cut = 64;
    while (cut > 0 && (static_cast<unsigned char>(out[cut]) & 0xC0) == 0x80) cut--;
    out.resize(cut);
  }
  return out.empty() ? std::string("Device") : out;
}

std::string make_discovery(const DeviceInfo& d, uint16_t tcpPort, bool reply) {
  return std::string(reply ? "LDRP1R|" : "LDRP1|") + to_hex(d.id.data(), 16) + "|" + std::to_string(tcpPort) + "|" + std::string(1, char(d.platform)) +
         "|" + clean_name(d.name);
}

bool parse_discovery(const std::string& line, DeviceInfo* d, uint16_t* tcpPort, bool* reply) {
  if (line.size() > 200) return false;
  std::vector<std::string> parts;
  size_t start = 0;
  for (int i = 0; i < 4; i++) {
    size_t bar = line.find('|', start);
    if (bar == std::string::npos) return false;
    parts.push_back(line.substr(start, bar - start));
    start = bar + 1;
  }
  parts.push_back(line.substr(start));
  if (parts[0] != "LDRP1" && parts[0] != "LDRP1R") return false;
  if (reply) *reply = parts[0] == "LDRP1R";
  DeviceInfo x;
  if (!from_hex(parts[1], x.id.data(), 16)) return false;
  if (parts[2].empty() || parts[2].size() > 5 || parts[2].find_first_not_of("0123456789") != std::string::npos)
    return false;
  int port = std::stoi(parts[2]);
  if (port < 1 || port > 65535) return false;
  if (parts[3].size() != 1) return false;
  x.platform = uint8_t(parts[3][0]);
  x.name = clean_name(parts[4]);
  *d = x;
  *tcpPort = uint16_t(port);
  return true;
}

std::string make_pull(const std::array<uint8_t, 16>& id, uint16_t tcpPort, uint64_t token) {
  uint8_t t[8];
  for (int i = 0; i < 8; i++) t[i] = uint8_t(token >> (56 - 8 * i));
  return "LDRP1P|" + to_hex(id.data(), 16) + "|" + std::to_string(tcpPort) + "|" + to_hex(t, 8);
}

bool parse_pull(const std::string& line, std::array<uint8_t, 16>* id, uint16_t* tcpPort, uint64_t* token) {
  if (line.size() > 100 || line.compare(0, 7, "LDRP1P|") != 0) return false;
  std::vector<std::string> p;
  size_t start = 0;
  while (true) {
    size_t bar = line.find('|', start);
    p.push_back(line.substr(start, bar == std::string::npos ? std::string::npos : bar - start));
    if (bar == std::string::npos) break;
    start = bar + 1;
  }
  if (p.size() != 4) return false;
  std::array<uint8_t, 16> i{};
  uint8_t t[8];
  if (!from_hex(p[1], i.data(), 16) || !from_hex(p[3], t, 8)) return false;
  if (p[2].empty() || p[2].size() > 5 || p[2].find_first_not_of("0123456789") != std::string::npos) return false;
  int port = std::stoi(p[2]);
  if (port < 1 || port > 65535) return false;
  uint64_t tok = 0;
  for (int k = 0; k < 8; k++) tok = tok << 8 | t[k];
  *id = i;
  *tcpPort = uint16_t(port);
  *token = tok;
  return true;
}

// ================================================================== engine
const char* result_name(Result r) {
  switch (r) {
    case Result::Ok: return "ok";
    case Result::Rejected: return "rejected";
    case Result::Cancelled: return "cancelled";
    case Result::IoError: return "I/O error";
    case Result::ProtocolError: return "protocol error";
    case Result::ChecksumError: return "checksum error";
  }
  return "?";
}

bool send_message(Stream& s, uint8_t type, const std::vector<uint8_t>& payload) {
  Writer h;
  h.u8(type);
  h.u32(uint32_t(payload.size()));
  if (!s.write_all(h.b.data(), h.b.size())) return false;
  return payload.empty() || s.write_all(payload.data(), payload.size());
}

bool recv_message(Stream& s, uint8_t* type, std::vector<uint8_t>* payload) {
  uint8_t h[5];
  if (!s.read_exact(h, 5)) return false;
  Reader r(h, 5);
  *type = r.u8();
  uint32_t len = r.u32();
  if (len > kMaxControl) return false;
  payload->clear();
  // read in steps: a lying peer must not make us allocate 128 MiB before sending anything
  const size_t step = 1u << 20;
  size_t got = 0;
  while (got < len) {
    size_t n = std::min<size_t>(step, len - got);
    payload->resize(got + n);
    if (!s.read_exact(payload->data() + got, n)) return false;
    got += n;
  }
  return true;
}

static uint64_t new_transfer_id(const void* salt) {
  uint64_t t = uint64_t(std::chrono::system_clock::now().time_since_epoch().count());
  return t * 0x9E3779B97F4A7C15ull ^ uint64_t(reinterpret_cast<uintptr_t>(salt));
}

Result send_transfer(Stream& s, const DeviceInfo& self, const std::vector<Entry>& entries, Source& src, Progress& pr,
                     DeviceInfo* peer, uint8_t* reason) {
  uint8_t type = 0;
  std::vector<uint8_t> p;
  if (!send_message(s, M_HELLO, encode_hello(self))) return Result::IoError;
  if (!recv_message(s, &type, &p)) return Result::IoError;
  DeviceInfo pe;
  if (type != M_HELLO_ACK || !decode_hello(p, &pe)) return Result::ProtocolError;
  if (peer) *peer = pe;

  uint64_t tid = new_transfer_id(&entries);
  uint64_t total = 0;
  for (const auto& e : entries)
    if (!e.isDir) total += e.size;
  if (!send_message(s, M_OFFER, encode_offer(tid, entries))) return Result::IoError;
  if (!recv_message(s, &type, &p)) return Result::IoError;
  if (type == M_REJECT) {
    Reader r(p.data(), p.size());
    r.u64();
    uint8_t why = r.u8();
    if (reason) *reason = why;
    return Result::Rejected;
  }
  if (type != M_ACCEPT || p.size() != 8) return Result::ProtocolError;
  {
    Reader r(p.data(), p.size());
    if (r.u64() != tid) return Result::ProtocolError;
  }

  std::vector<uint8_t> buf(kChunk);
  uint64_t done = 0;
  for (size_t i = 0; i < entries.size(); i++) {
    const Entry& e = entries[i];
    if (e.isDir) continue;
    std::unique_ptr<FileReader> rd = src.open(i);
    if (!rd) return Result::IoError;
    uint64_t remaining = e.size;
    uint32_t crc = 0;
    pr.on_progress(done, total, e.path);
    while (remaining > 0) {
      if (pr.cancelled()) return Result::Cancelled;
      size_t want = size_t(std::min<uint64_t>(kChunk, remaining));
      size_t n = rd->read(buf.data(), want);
      if (n == 0) return Result::IoError;  // the file became shorter while it was sent
      crc = crc32_update(crc, buf.data(), n);
      if (!s.write_all(buf.data(), n)) return Result::IoError;
      remaining -= n;
      done += n;
      pr.on_progress(done, total, e.path);
    }
    Writer w;
    w.u32(crc);
    if (!s.write_all(w.b.data(), 4)) return Result::IoError;
  }
  pr.on_progress(done, total, std::string());

  if (!recv_message(s, &type, &p)) return Result::IoError;
  if (type != M_DONE || p.size() != 21) return Result::ProtocolError;
  Reader r(p.data(), p.size());
  r.u64();
  switch (r.u8()) {
    case D_OK: return Result::Ok;
    case D_IO_ERROR: return Result::IoError;
    case D_CHECKSUM: return Result::ChecksumError;
    default: return Result::ProtocolError;
  }
}

static void send_done(Stream& s, uint64_t tid, uint8_t status, uint32_t files, uint64_t bytes) {
  Writer w;
  w.u64(tid);
  w.u8(status);
  w.u32(files);
  w.u64(bytes);
  send_message(s, M_DONE, w.b);
}

static void send_reject(Stream& s, uint64_t tid, uint8_t reason) {
  Writer w;
  w.u64(tid);
  w.u8(reason);
  send_message(s, M_REJECT, w.b);
}

Result receive_transfer(Stream& s, const DeviceInfo& self, const std::function<bool(const Incoming&)>& ask, Sink& sink,
                        Progress& pr, Incoming* info) {
  uint8_t type = 0;
  std::vector<uint8_t> p;
  if (!recv_message(s, &type, &p)) return Result::IoError;
  Incoming in;
  if (type != M_HELLO || !decode_hello(p, &in.peer)) return Result::ProtocolError;
  if (!send_message(s, M_HELLO_ACK, encode_hello(self))) return Result::IoError;

  if (!recv_message(s, &type, &p)) return Result::IoError;
  if (type != M_OFFER) return Result::ProtocolError;
  if (!decode_offer(p, &in.transferId, &in.entries, &in.totalBytes)) {
    send_reject(s, 0, R_BAD_REQUEST);
    return Result::ProtocolError;
  }
  for (const auto& e : in.entries)
    if (!e.isDir) in.fileCount++;
  if (info) *info = in;

  if (!ask(in)) {
    send_reject(s, in.transferId, R_DECLINED);
    return Result::Rejected;
  }
  {
    Writer w;
    w.u64(in.transferId);
    if (!send_message(s, M_ACCEPT, w.b)) return Result::IoError;
  }

  std::vector<uint8_t> buf(kChunk);
  uint64_t done = 0;
  uint32_t files = 0;
  for (const Entry& e : in.entries) {
    if (e.isDir) {
      if (!sink.make_dir(e.path)) {
        send_done(s, in.transferId, D_IO_ERROR, files, done);
        return Result::IoError;
      }
      continue;
    }
    std::unique_ptr<FileWriter> w = sink.create_file(e.path);
    if (!w) {
      send_done(s, in.transferId, D_IO_ERROR, files, done);
      return Result::IoError;
    }
    uint64_t remaining = e.size;
    uint32_t crc = 0;
    pr.on_progress(done, in.totalBytes, e.path);
    while (remaining > 0) {
      if (pr.cancelled()) {
        w->discard();
        return Result::Cancelled;
      }
      size_t n = size_t(std::min<uint64_t>(kChunk, remaining));
      if (!s.read_exact(buf.data(), n)) {
        w->discard();
        return Result::IoError;
      }
      crc = crc32_update(crc, buf.data(), n);
      if (!w->write(buf.data(), n)) {
        w->discard();
        send_done(s, in.transferId, D_IO_ERROR, files, done);
        return Result::IoError;
      }
      remaining -= n;
      done += n;
      pr.on_progress(done, in.totalBytes, e.path);
    }
    uint8_t tail[4];
    if (!s.read_exact(tail, 4)) {
      w->discard();
      return Result::IoError;
    }
    Reader r(tail, 4);
    if (r.u32() != crc) {
      w->discard();
      send_done(s, in.transferId, D_CHECKSUM, files, done);
      return Result::ChecksumError;
    }
    if (!w->finish(e.mtimeMs)) {
      send_done(s, in.transferId, D_IO_ERROR, files, done);
      return Result::IoError;
    }
    files++;
  }
  pr.on_progress(done, in.totalBytes, std::string());
  send_done(s, in.transferId, D_OK, files, done);
  return Result::Ok;
}

}  // namespace ld
