// LocalDrop settings: one small text file (key=value), portable and tolerant to damage.
#pragma once
#include "ld_core.h"

namespace ld {

struct TrustedDevice {
  std::string id;    // 32 hex digits
  std::string name;
};

struct Settings {
  DeviceInfo self;                   // id (made once), name, platform
  std::string receiveDir;            // UTF-8
  uint16_t tcpPort = kDefaultTcpPort;
  bool autoAccept = true;            // accept without asking from trusted devices
  bool firewallAsked = false;        // the "allow in the Windows firewall" question was shown once
  std::string lang = "auto";         // "auto" (the Windows language), "en", "hy" or "ru"
  bool hintDone = false;             // the "How it works" card was closed / a transfer worked
  std::vector<TrustedDevice> trusted;

  bool is_trusted(const std::array<uint8_t, 16>& id) const;
  void add_trusted(const DeviceInfo& d);
  void remove_trusted(const std::string& idHex);
};

std::string settings_to_text(const Settings& s);
void settings_from_text(const std::string& text, Settings* s);  // missing / bad values keep what `s` has
void ensure_device_id(Settings* s);                              // random id if there is none yet

}  // namespace ld
