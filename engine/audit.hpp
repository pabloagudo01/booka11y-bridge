// BookA11y Bridge audit engine: orchestrates ONIX + EPUB analysis and the cross-audit.
#pragma once
#include <string>
#include <vector>

namespace bn {

struct XsdError {
  int line = 0;
  std::string code;
  std::string message;
};

struct XsdResult {
  int index = 0;
  std::string status = "not_run";  // valid | invalid | skipped | not_run
  std::string schema;
  std::string engine;
  std::string ns;
  std::vector<XsdError> errors;
};

struct XsdSet {
  std::vector<XsdResult> items;
  std::string parse_error;
};

// Parses the XSD-result JSON document supplied by the host (native libxml2 or libxml2-wasm).
bool parse_xsd_set(const std::string& json, XsdSet& out);

// Full deterministic audit of one ONIX message against one EPUB. Returns canonical JSON.
std::string audit_to_json(const std::string& onix_xml, const std::string& epub_zip, const XsdSet* xsd);

// Human-readable rule catalogue (used by `booka11y rules`).
std::string rules_catalogue_json();

const char* engine_version();

}  // namespace bn
