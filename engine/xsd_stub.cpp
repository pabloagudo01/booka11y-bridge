// WASI builds do not link libxml2: XSD validation is supplied by the host (libxml2-wasm in the browser).
#include "xsd_native.hpp"
#include "json.hpp"

namespace bn {
std::string xsd_validate_onix_native(const std::string&, const std::string&, bool) {
  return "{\"items\":[{\"index\":0,\"status\":\"not_run\",\"schema\":\"\",\"engine\":\"\",\"namespace\":\"\",\"errors\":[]}]}";
}
}  // namespace bn
