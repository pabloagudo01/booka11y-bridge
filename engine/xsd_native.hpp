// Native XSD validation for ONIX 3.0 / 3.1 messages using libxml2 (CLI only).
#pragma once
#include <string>

namespace bn {

// Validates `xml` against the bundled EDItEUR ONIX XSD selected from the namespace.
// Returns the XSD-result JSON expected by audit.hpp (index 0), and sets `schema_path`.
std::string xsd_validate_onix_native(const std::string& xml, const std::string& schema_root, bool enabled);

}  // namespace bn
