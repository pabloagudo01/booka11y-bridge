// Safe ZIP reader for EPUB containers built on miniz (MIT, Rich Geldreich / Valve).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace bn {

struct ZipEntry {
  std::string name;
  uint64_t usize = 0;
  uint64_t csize = 0;
  bool is_dir = false;
};

class ZipArchive {
 public:
  ~ZipArchive();
  ZipArchive() = default;
  ZipArchive(const ZipArchive&) = delete;
  ZipArchive& operator=(const ZipArchive&) = delete;

  // `data` must outlive this archive.
  bool open(const std::string& data, std::string& err);
  bool has(const std::string& name) const;
  // Reads a single entry with hard size and expansion-ratio limits.
  bool read(const std::string& name, std::string& out, std::string& err, size_t max_size = 32u * 1024 * 1024);
  const std::vector<ZipEntry>& entries() const { return entries_; }

 private:
  const std::string* data_ = nullptr;
  void* zip_ = nullptr;  // mz_zip_archive*
  std::vector<ZipEntry> entries_;
  bool open_ = false;
};

}  // namespace bn
