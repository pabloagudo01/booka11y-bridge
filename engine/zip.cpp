// Safe ZIP reader for EPUB containers built on miniz.
#include "zip.hpp"

#include <cstring>
#include <memory>

#include "miniz.h"

namespace bn {

namespace {
struct ZipImpl {
  mz_zip_archive arc;
  bool inited = false;
};
constexpr size_t kMaxEntries = 4096;
}  // namespace

ZipArchive::~ZipArchive() {
  if (zip_) {
    auto* z = static_cast<ZipImpl*>(zip_);
    if (z->inited) mz_zip_reader_end(&z->arc);
    delete z;
  }
}

bool ZipArchive::open(const std::string& data, std::string& err) {
  if (zip_) {
    err = "archive already open";
    return false;
  }
  if (data.size() < 22) {
    err = "file too small to be a ZIP archive";
    return false;
  }
  auto* z = new ZipImpl();
  std::memset(&z->arc, 0, sizeof(z->arc));
  if (!mz_zip_reader_init_mem(&z->arc, data.data(), data.size(), 0)) {
    delete z;
    err = "not a valid ZIP archive (central directory could not be read)";
    return false;
  }
  z->inited = true;
  zip_ = z;
  data_ = &data;
  open_ = true;
  mz_uint n = mz_zip_reader_get_num_files(&z->arc);
  if (n > kMaxEntries) {
    err = "ZIP archive has too many entries";
    return false;
  }
  entries_.reserve(n);
  for (mz_uint i = 0; i < n; ++i) {
    mz_zip_archive_file_stat st;
    if (!mz_zip_reader_file_stat(&z->arc, i, &st)) {
      err = "corrupt ZIP central directory entry";
      return false;
    }
    ZipEntry e;
    e.name.assign(st.m_filename, st.m_filename ? std::strlen(st.m_filename) : 0);
    e.usize = st.m_uncomp_size;
    e.csize = st.m_comp_size;
    e.is_dir = mz_zip_reader_is_file_a_directory(&z->arc, i) != 0;
    entries_.push_back(std::move(e));
  }
  return true;
}

bool ZipArchive::has(const std::string& name) const {
  for (const auto& e : entries_)
    if (e.name == name) return true;
  return false;
}

bool ZipArchive::read(const std::string& name, std::string& out, std::string& err, size_t max_size) {
  out.clear();
  if (!open_) {
    err = "archive not open";
    return false;
  }
  auto* z = static_cast<ZipImpl*>(zip_);
  mz_uint n = mz_zip_reader_get_num_files(&z->arc);
  for (mz_uint i = 0; i < n; ++i) {
    mz_zip_archive_file_stat st;
    if (!mz_zip_reader_file_stat(&z->arc, i, &st)) continue;
    std::string en(st.m_filename, st.m_filename ? std::strlen(st.m_filename) : 0);
    if (en != name) continue;
    if (st.m_is_directory) {
      err = "entry is a directory";
      return false;
    }
    if (st.m_uncomp_size > max_size) {
      err = "entry exceeds size limit";
      return false;
    }
    // Expansion-ratio guard against decompression bombs (legitimate XHTML/OPF never
    // expands more than a few hundred times; allow generous headroom for tiny files).
    if (st.m_comp_size > 0 && st.m_uncomp_size > 1024 * 1024 &&
        st.m_uncomp_size > st.m_comp_size * 250) {
      err = "entry exceeds maximum compression ratio";
      return false;
    }
    size_t sz = 0;
    void* p = mz_zip_reader_extract_to_heap(&z->arc, i, &sz, 0);
    if (!p) {
      err = "entry could not be decompressed (corrupt data or CRC mismatch)";
      return false;
    }
    out.assign(static_cast<const char*>(p), sz);
    mz_free(p);
    return true;
  }
  err = "entry not found in archive: " + name;
  return false;
}

}  // namespace bn
