#include "ld_fs.h"

#include <chrono>
#include <cstdio>
#include <map>
#include <set>
#include <system_error>

namespace fs = std::filesystem;

namespace ld {

fs::path path_from_utf8(const std::string& s) { return fs::u8path(s); }
std::string path_to_utf8(const fs::path& p) { return p.u8string(); }

// file times <-> milliseconds since 1970 (the std::filesystem clock has its own epoch)
static int64_t to_unix_ms(fs::file_time_type ft) {
  using namespace std::chrono;
  auto sys = system_clock::now() + (ft - fs::file_time_type::clock::now());
  return duration_cast<milliseconds>(sys.time_since_epoch()).count();
}
static fs::file_time_type from_unix_ms(int64_t ms) {
  using namespace std::chrono;
  auto delta = system_clock::time_point(milliseconds(ms)) - system_clock::now();
  return fs::file_time_type::clock::now() + duration_cast<fs::file_time_type::duration>(delta);
}

#ifdef _WIN32
// paths longer than ~260 characters need the "\\?\" prefix on Windows
static fs::path long_path(const fs::path& p) {
  const std::wstring& w = p.native();
  if (w.size() < 240 || w.rfind(L"\\\\?\\", 0) == 0 || w.size() < 3 || w[1] != L':') return p;
  std::wstring out = L"\\\\?\\";
  for (wchar_t c : w) out += (c == L'/') ? L'\\' : c;
  return fs::path(out);
}
#else
static fs::path long_path(const fs::path& p) { return p; }
#endif

// ================================================================== sending
static std::string unique_top_name(const std::string& name, std::set<std::string>& used) {
  std::string cand = name;
  for (int n = 1; used.count(cand) && n < 100000; n++) cand = name + " (" + std::to_string(n) + ")";
  used.insert(cand);
  return cand;
}

SendPlan build_send_plan(const std::vector<std::string>& pathsUtf8) {
  SendPlan plan;
  std::set<std::string> usedTop;
  auto add_file = [&](const std::string& wire, const fs::path& p, uintmax_t size, int64_t mtime) {
    Entry e;
    e.path = wire;
    e.size = size;
    e.mtimeMs = mtime;
    plan.entries.push_back(e);
    plan.localPaths.push_back(path_to_utf8(p));
    plan.totalBytes += size;
    plan.fileCount++;
  };
  auto add_dir = [&](const std::string& wire) {
    Entry e;
    e.isDir = true;
    e.path = wire;
    plan.entries.push_back(e);
    plan.localPaths.push_back(std::string());
  };

  for (const std::string& pathStr : pathsUtf8) {
    std::error_code ec;
    fs::path p = path_from_utf8(pathStr);
    if (p.has_filename() == false) p = p.parent_path();  // "C:\folder\" -> "C:\folder"
    std::string name = path_to_utf8(p.filename());
    if (name.empty() || plan.entries.size() >= kMaxEntries) { plan.skipped++; continue; }
    fs::file_status st = fs::status(p, ec);
    if (ec) { plan.skipped++; continue; }
    std::string top = unique_top_name(name, usedTop);
    if (fs::is_regular_file(st)) {
      uintmax_t size = fs::file_size(p, ec);
      if (ec) { plan.skipped++; continue; }
      auto mt = fs::last_write_time(p, ec);
      add_file(top, p, size, ec ? 0 : to_unix_ms(mt));
    } else if (fs::is_directory(st)) {
      add_dir(top);
      fs::recursive_directory_iterator it(p, fs::directory_options::skip_permission_denied, ec), end;
      if (ec) { plan.skipped++; continue; }
      for (; it != end; it.increment(ec)) {
        if (ec) { plan.skipped++; ec.clear(); continue; }
        const fs::directory_entry& de = *it;
        std::error_code e2;
        if (de.is_symlink(e2)) { plan.skipped++; it.disable_recursion_pending(); continue; }
        bool isDir = de.is_directory(e2), isFile = de.is_regular_file(e2);
        if (!isDir && !isFile) { plan.skipped++; continue; }
        fs::path rel = fs::relative(de.path(), p, e2);
        if (e2 || rel.empty()) { plan.skipped++; continue; }
        std::string wire = top + "/" + rel.generic_u8string();
        // a path that the receiver would refuse (too long / too deep / too many items) is skipped
        size_t depth = 1;
        for (char c : wire) depth += (c == '/');
        if (wire.size() > 1000 || depth > 60 || plan.entries.size() >= kMaxEntries) {
          plan.skipped++;
          if (isDir) it.disable_recursion_pending();
          continue;
        }
        if (isDir) {
          add_dir(wire);
        } else {
          uintmax_t size = de.file_size(e2);
          if (e2) { plan.skipped++; continue; }
          auto mt = de.last_write_time(e2);
          add_file(wire, de.path(), size, e2 ? 0 : to_unix_ms(mt));
        }
      }
    } else {
      plan.skipped++;
    }
  }
  return plan;
}

namespace {
// plain C stdio, unbuffered (we read / write in 256 KB blocks): much lighter than iostreams
FILE* open_file(const fs::path& p, bool write) {
#ifdef _WIN32
  return _wfopen(long_path(p).c_str(), write ? L"wb" : L"rb");
#else
  return std::fopen(p.c_str(), write ? "wb" : "rb");
#endif
}

class DiskReader : public FileReader {
 public:
  explicit DiskReader(const fs::path& p) : f_(open_file(p, false)) {
    if (f_) std::setvbuf(f_, nullptr, _IONBF, 0);
  }
  ~DiskReader() override { if (f_) std::fclose(f_); }
  bool ok() const { return f_ != nullptr; }
  size_t read(void* buf, size_t n) override { return std::fread(buf, 1, n, f_); }

 private:
  FILE* f_;
};

class DiskSource : public Source {
 public:
  explicit DiskSource(const SendPlan& plan) : paths_(plan.localPaths) {}
  std::unique_ptr<FileReader> open(size_t i) override {
    if (i >= paths_.size() || paths_[i].empty()) return nullptr;
    std::unique_ptr<DiskReader> r(new DiskReader(path_from_utf8(paths_[i])));
    if (!r->ok()) return nullptr;
    return std::unique_ptr<FileReader>(r.release());
  }

 private:
  std::vector<std::string> paths_;
};
}  // namespace

std::unique_ptr<Source> make_disk_source(const SendPlan& plan) { return std::unique_ptr<Source>(new DiskSource(plan)); }

// ================================================================== receiving
namespace {
fs::path unique_path(const fs::path& wanted, bool isFile) {
  std::error_code ec;
  if (!fs::exists(long_path(wanted), ec)) return wanted;
  std::string stem = path_to_utf8(isFile ? wanted.stem() : wanted.filename());
  std::string ext = isFile ? path_to_utf8(wanted.extension()) : std::string();
  for (int n = 1; n < 100000; n++) {
    fs::path cand = wanted.parent_path() / path_from_utf8(stem + " (" + std::to_string(n) + ")" + ext);
    if (!fs::exists(long_path(cand), ec)) return cand;
  }
  return wanted;
}

class DiskWriter : public FileWriter {
 public:
  explicit DiskWriter(const fs::path& p) : path_(p), f_(open_file(p, true)) {
    if (f_) std::setvbuf(f_, nullptr, _IONBF, 0);
  }
  ~DiskWriter() override { if (f_) std::fclose(f_); }
  bool ok() const { return f_ != nullptr; }
  bool write(const void* buf, size_t n) override { return std::fwrite(buf, 1, n, f_) == n; }
  bool finish(int64_t mtimeMs) override {
    bool good = std::fclose(f_) == 0;
    f_ = nullptr;
    if (!good) return false;
    if (mtimeMs > 0) {
      std::error_code ec;
      fs::last_write_time(long_path(path_), from_unix_ms(mtimeMs), ec);  // best effort
    }
    return true;
  }
  void discard() override {
    if (f_) std::fclose(f_);
    f_ = nullptr;
    std::error_code ec;
    fs::remove(long_path(path_), ec);
  }

 private:
  fs::path path_;
  FILE* f_;
};

class DiskSink : public Sink {
 public:
  explicit DiskSink(const std::string& root) : root_(path_from_utf8(root)) {}
  bool make_dir(const std::string& wire) override {
    fs::path p = target(wire, false);
    if (p.empty()) return false;
    std::error_code ec;
    fs::create_directories(long_path(p), ec);
    return !ec;
  }
  std::unique_ptr<FileWriter> create_file(const std::string& wire) override {
    fs::path p = target(wire, true);
    if (p.empty()) return nullptr;
    std::error_code ec;
    fs::create_directories(long_path(p.parent_path()), ec);
    if (ec) return nullptr;
    p = unique_path(p, true);  // never overwrite
    std::unique_ptr<DiskWriter> w(new DiskWriter(p));
    if (!w->ok()) return nullptr;
    return std::unique_ptr<FileWriter>(w.release());
  }

 private:
  fs::path target(const std::string& wire, bool isFile) {
    std::vector<std::string> comps;
    if (!safe_path(wire, &comps)) return fs::path();
    auto it = top_.find(comps[0]);
    if (it == top_.end()) {
      bool topIsFile = isFile && comps.size() == 1;
      fs::path u = unique_path(root_ / path_from_utf8(comps[0]), topIsFile);
      it = top_.emplace(comps[0], path_to_utf8(u.filename())).first;
    }
    fs::path p = root_ / path_from_utf8(it->second);
    for (size_t i = 1; i < comps.size(); i++) p /= path_from_utf8(comps[i]);
    return p;
  }
  fs::path root_;
  std::map<std::string, std::string> top_;  // first path component -> the unique name it was given
};
}  // namespace

std::unique_ptr<Sink> make_disk_sink(const std::string& rootUtf8) {
  return std::unique_ptr<Sink>(new DiskSink(rootUtf8));
}


bool read_text_file(const std::string& pathUtf8, std::string* out) {
  FILE* f = open_file(path_from_utf8(pathUtf8), false);
  if (!f) return false;
  char buf[4096];
  size_t n;
  out->clear();
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0 && out->size() < (1u << 22)) out->append(buf, n);
  std::fclose(f);
  return true;
}

bool write_text_file(const std::string& pathUtf8, const std::string& text) {
  fs::path p = path_from_utf8(pathUtf8);
  std::error_code ec;
  fs::create_directories(p.parent_path(), ec);
  FILE* f = open_file(p, true);
  if (!f) return false;
  bool ok = std::fwrite(text.data(), 1, text.size(), f) == text.size();
  return std::fclose(f) == 0 && ok;
}

}  // namespace ld
