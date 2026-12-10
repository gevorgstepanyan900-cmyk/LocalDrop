// LocalDrop file system layer (std::filesystem): what is sent, where it is saved. Paths are UTF-8 strings.
#pragma once
#include <filesystem>

#include "ld_core.h"

namespace ld {

struct SendPlan {
  std::vector<Entry> entries;            // the manifest (folders first, then their content)
  std::vector<std::string> localPaths;   // parallel to entries ("" for folders)
  uint64_t totalBytes = 0;
  size_t fileCount = 0;
  size_t skipped = 0;                    // symlinks, unreadable or too deep / too long items
};

std::filesystem::path path_from_utf8(const std::string& s);
std::string path_to_utf8(const std::filesystem::path& p);

// Files and folders chosen by the user -> manifest. Top-level names are made unique.
SendPlan build_send_plan(const std::vector<std::string>& pathsUtf8);
std::unique_ptr<Source> make_disk_source(const SendPlan& plan);

// Saves into `rootUtf8`; nothing is ever overwritten ("name (1).ext"), names are made safe for the file system.
std::unique_ptr<Sink> make_disk_sink(const std::string& rootUtf8);

// small text files (settings), UTF-8 path
bool read_text_file(const std::string& pathUtf8, std::string* out);
bool write_text_file(const std::string& pathUtf8, const std::string& text);

}  // namespace ld
