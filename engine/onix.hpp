// ONIX 3.0 / 3.1 BookProduct message analysis (ONIX for Books, EDItEUR).
#pragma once
#include <string>
#include <vector>

namespace bn {

struct OnixPff {
  std::string type;
  std::string value;
  std::string description;
  int line = 0;
};

struct OnixProduct {
  std::string record_reference;
  std::string title;
  std::string product_form;
  std::string format_version_code;  // ProductFormFeatureType 15 (List 220) or 10
  std::vector<std::string> isbns_raw;
  std::vector<std::string> isbns;  // normalised ISBN-13
  std::vector<OnixPff> pffs;
  std::vector<std::string> a11y_codes;      // List 196 codes from PFF type 09 (in document order, deduplicated)
  std::vector<std::string> feature_codes;   // subset of a11y_codes that describe features
  std::vector<std::string> hazards;         // List 143 codes from PFF type 12
  std::vector<std::string> conformance;     // 01-06
  std::vector<std::string> wcag_versions;   // 80,81,82
  std::vector<std::string> wcag_levels;     // 84,85,86
  std::vector<std::string> exemptions;      // 75,76,77
  std::string summary;
  std::string certifier;
  std::string credential;
  std::string certifier_report;
  std::string assessment_date;
  bool has_a11y_type09() const { return !a11y_codes.empty() || has_summary; }
  bool has_summary = false;
  bool has_hazard_type12 = false;
};

struct OnixParse {
  bool ok = false;
  std::string error;
  int line = 0, col = 0;
  std::string release;
  std::string format;  // reference | short
  std::string ns;
  std::vector<OnixProduct> products;
  std::vector<std::string> parse_warnings;
};

bool parse_onix(const std::string& xml, OnixParse& out);

// True when `code` is a valid List 196 code (ONIX 3.0.8 / 3.1.3, Issue 75).
bool is_valid_list196(const std::string& code);
// True when `code` is one of the accessibility hazard codes of List 143.
bool is_a11y_hazard_code(const std::string& code);
// Human label for a List 196 code.
std::string list196_label(const std::string& code);
// Short human label for a List 143 hazard code.
std::string hazard_label(const std::string& code);
// True when a List 196 code describes a feature claim that can be observed in EPUB content.
bool is_observable_feature(const std::string& code);

}  // namespace bn
