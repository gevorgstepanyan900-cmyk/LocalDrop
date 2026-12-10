#include "ld_settings.h"

#include <chrono>
#include <random>

namespace ld {

static std::string one_line(const std::string& v) {
  std::string o;
  for (char c : v) o += (c == '\r' || c == '\n') ? ' ' : c;
  return o;
}

bool Settings::is_trusted(const std::array<uint8_t, 16>& id) const {
  std::string h = to_hex(id.data(), 16);
  for (const auto& t : trusted)
    if (t.id == h) return true;
  return false;
}

void Settings::add_trusted(const DeviceInfo& d) {
  if (is_trusted(d.id)) return;
  trusted.push_back({to_hex(d.id.data(), 16), clean_name(d.name)});
  if (trusted.size() > 200) trusted.erase(trusted.begin());
}

void Settings::remove_trusted(const std::string& idHex) {
  for (size_t i = 0; i < trusted.size(); i++)
    if (trusted[i].id == idHex) { trusted.erase(trusted.begin() + long(i)); return; }
}

std::string settings_to_text(const Settings& s) {
  std::string t = "# LocalDrop settings\n";
  t += "id=" + to_hex(s.self.id.data(), 16) + "\n";
  t += "name=" + one_line(clean_name(s.self.name)) + "\n";
  t += "dir=" + one_line(s.receiveDir) + "\n";
  t += "port=" + std::to_string(s.tcpPort) + "\n";
  t += std::string("auto_accept=") + (s.autoAccept ? "1" : "0") + "\n";
  t += std::string("fw_asked=") + (s.firewallAsked ? "1" : "0") + "\n";
  t += "lang=" + s.lang + "\n";
  t += std::string("hint_done=") + (s.hintDone ? "1" : "0") + "\n";
  for (const auto& d : s.trusted) t += "trusted=" + d.id + "|" + one_line(d.name) + "\n";
  return t;
}

void settings_from_text(const std::string& text, Settings* s) {
  size_t pos = 0;
  bool trustedSeen = false;
  while (pos <= text.size()) {
    size_t eol = text.find('\n', pos);
    std::string line = text.substr(pos, eol == std::string::npos ? std::string::npos : eol - pos);
    pos = eol == std::string::npos ? text.size() + 1 : eol + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    std::string key = line.substr(0, eq), val = line.substr(eq + 1);
    if (key == "id") {
      std::array<uint8_t, 16> id;
      if (from_hex(val, id.data(), 16)) s->self.id = id;
    } else if (key == "name") {
      s->self.name = clean_name(val);
    } else if (key == "dir") {
      if (!val.empty()) s->receiveDir = val;
    } else if (key == "port") {
      if (!val.empty() && val.size() <= 5 && val.find_first_not_of("0123456789") == std::string::npos) {
        int p = std::stoi(val);
        if (p >= 1024 && p <= 65535) s->tcpPort = uint16_t(p);
      }
    } else if (key == "auto_accept") {
      s->autoAccept = val != "0";
    } else if (key == "fw_asked") {
      s->firewallAsked = val == "1";
    } else if (key == "lang") {
      if (val == "auto" || val == "en" || val == "hy" || val == "ru") s->lang = val;
    } else if (key == "hint_done") {
      s->hintDone = val == "1";
    } else if (key == "trusted") {
      if (!trustedSeen) { s->trusted.clear(); trustedSeen = true; }
      size_t bar = val.find('|');
      std::string id = val.substr(0, bar);
      uint8_t tmp[16];
      if (from_hex(id, tmp, 16)) s->trusted.push_back({id, bar == std::string::npos ? std::string() : clean_name(val.substr(bar + 1))});
    }
  }
}

void ensure_device_id(Settings* s) {
  bool zero = true;
  for (uint8_t b : s->self.id) zero = zero && b == 0;
  if (!zero) return;
  std::random_device rd;
  std::mt19937_64 gen((uint64_t(rd()) << 32) ^ rd() ^ uint64_t(std::chrono::high_resolution_clock::now().time_since_epoch().count()));
  for (size_t i = 0; i < 16; i += 8) {
    uint64_t v = gen();
    for (size_t k = 0; k < 8; k++) s->self.id[i + k] = uint8_t(v >> (8 * k));
  }
  s->self.id[0] |= 1;  // never all zero
}

}  // namespace ld
