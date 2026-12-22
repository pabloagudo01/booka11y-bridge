// Browser / WASI-reactor ABI for BookA11y Bridge. No syscalls, no network, no uploads:
// every byte stays inside the WASM linear memory of the calling tab.
#include <cstdint>
#include <cstdlib>
#include <string>

#include "audit.hpp"

namespace {
std::string g_out;
}

extern "C" {

__attribute__((export_name("bn_abi_version"))) int32_t bn_abi_version() { return 1; }

__attribute__((export_name("bn_engine_version"))) const char* bn_engine_version() { return bn::engine_version(); }

__attribute__((export_name("bn_alloc"))) uint8_t* bn_alloc(uint32_t n) {
  return static_cast<uint8_t*>(std::malloc(n ? n : 1));
}

__attribute__((export_name("bn_free"))) void bn_free(uint8_t* p) { std::free(p); }

__attribute__((export_name("bn_out_ptr"))) const uint8_t* bn_out_ptr() { return reinterpret_cast<const uint8_t*>(g_out.data()); }

__attribute__((export_name("bn_out_len"))) uint32_t bn_out_len() { return static_cast<uint32_t>(g_out.size()); }

// Runs a full audit. `xsd_json` may be NULL/0 when no schema result is supplied.
// Returns the byte length of the canonical JSON report; read it with bn_out_ptr()/bn_out_len().
__attribute__((export_name("bn_audit"))) uint32_t bn_audit(const uint8_t* onix, uint32_t n_onix, const uint8_t* epub,
                                                          uint32_t n_epub, const uint8_t* xsd_json, uint32_t n_xsd) {
  std::string onix_xml(reinterpret_cast<const char*>(onix), n_onix);
  std::string epub_zip(reinterpret_cast<const char*>(epub), n_epub);
  bn::XsdSet xsd;
  bool have_xsd = false;
  if (xsd_json && n_xsd > 0) {
    std::string xj(reinterpret_cast<const char*>(xsd_json), n_xsd);
    bn::parse_xsd_set(xj, xsd);
    have_xsd = true;
  }
  g_out = bn::audit_to_json(onix_xml, epub_zip, have_xsd ? &xsd : nullptr);
  return static_cast<uint32_t>(g_out.size());
}

// Returns the rule catalogue JSON length; read it with bn_out_ptr()/bn_out_len().
__attribute__((export_name("bn_rules"))) uint32_t bn_rules() {
  g_out = bn::rules_catalogue_json();
  return static_cast<uint32_t>(g_out.size());
}

}  // extern "C"
