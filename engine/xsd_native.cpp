// Native XSD validation for ONIX 3.0 / 3.1 messages using libxml2 (CLI only).
#include "xsd_native.hpp"

#include <map>
#include <mutex>

#include <libxml/parser.h>
#include <libxml/xmlschemas.h>
#include <libxml/xmlerror.h>

#include "json.hpp"

namespace bn {

namespace {

std::string trim_copy(const std::string& s);

struct Collector {
  std::vector<std::pair<int, std::string>> errors;
};

#if LIBXML_VERSION >= 21200
void structured_err(void* ctx, const xmlError* err) {
#else
void structured_err(void* ctx, xmlErrorPtr err) {
#endif
  auto* c = static_cast<Collector*>(ctx);
  if (!c || !err) return;
  std::string msg = err->message ? std::string(err->message) : std::string("schema validation error");
  msg = trim_copy(msg);
  c->errors.emplace_back(err->line > 0 ? err->line : 0, msg);
}

std::string trim_copy(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && (unsigned char)s[a] <= ' ') ++a;
  while (b > a && (unsigned char)s[b - 1] <= ' ') --b;
  size_t nl = s.find('\n', a);
  std::string o = s.substr(a, (nl != std::string::npos && nl < b ? nl : b) - a);
  return o;
}

struct SchemaEntry {
  std::string path;
  xmlSchemaPtr schema = nullptr;
  Collector compile_errors;
};

// Compiled schemas are cached for the lifetime of the process (a multi-pair CLI run validates one schema
// once). The cache owns the libxml2 xmlSchemaPtr objects and releases them in its destructor so a
// LeakSanitizer-instrumented run exits cleanly.
struct SchemaCache {
  std::mutex mu;
  std::map<std::string, SchemaEntry> entries;
  ~SchemaCache() {
    for (auto& kv : entries) {
      if (kv.second.schema) xmlSchemaFree(kv.second.schema);
    }
  }
};

SchemaCache& schema_cache() {
  static SchemaCache c;
  return c;
}

std::string status_json(const std::string& status, const std::string& schema, const std::string& ns,
                        const std::vector<std::pair<int, std::string>>& errors, const std::string& code) {
  std::string o = "{\"items\":[{\"index\":0,\"status\":" + jstr(status) + ",\"schema\":" + jstr(schema) + ",\"engine\":" +
                  jstr(std::string("libxml2 ") + LIBXML_DOTTED_VERSION) + ",\"namespace\":" + jstr(ns) + ",\"errors\":[";
  for (size_t i = 0; i < errors.size(); ++i) {
    if (i) o += ",";
    o += "{\"line\":" + std::to_string(errors[i].first) + ",\"code\":" + jstr(code) + ",\"message\":" + jstr(errors[i].second) + "}";
  }
  o += "]}]}";
  return o;
}

}  // namespace

std::string xsd_validate_onix_native(const std::string& xml, const std::string& schema_root, bool enabled) {
  if (!enabled) return "{\"items\":[{\"index\":0,\"status\":\"not_run\",\"schema\":\"\",\"engine\":\"\",\"namespace\":\"\",\"errors\":[]}]}";

  // Detect the ONIX namespace / root element.
  xmlDocPtr doc = xmlReadMemory(xml.data(), (int)xml.size(), "onix.xml", nullptr,
                                XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING | XML_PARSE_COMPACT);
  if (!doc) return status_json("skipped", "", "", {{0, "XML is not well-formed; schema validation was not attempted"}}, "XML_PARSE");
  xmlNodePtr root = xmlDocGetRootElement(doc);
  if (!root) {
    xmlFreeDoc(doc);
    return status_json("skipped", "", "", {{0, "XML document has no root element"}}, "XML_PARSE");
  }
  const char* ns_c = root->ns && root->ns->href ? (const char*)root->ns->href : "";
  std::string ns = ns_c;
  std::string rel_dir, rel_name, fname, schema_label;
  bool short_tag = ns.find("/short") != std::string::npos;
  if (ns.find("onix/3.0/") != std::string::npos) {
    rel_dir = "onix30";
    if (short_tag) {
      fname = "ONIX_BookProduct_3.0_short.xsd";
      schema_label = "ONIX 3.0 BookProduct XSD (short tag)";
    } else {
      fname = "ONIX_BookProduct_3.0_reference.xsd";
      schema_label = "ONIX 3.0 BookProduct XSD (reference tags)";
    }
  } else if (ns.find("onix/3.1/") != std::string::npos) {
    rel_dir = "onix31";
    if (short_tag) {
      fname = "ONIX_BookProduct_3.1_short.xsd";
      schema_label = "ONIX 3.1 BookProduct XSD (short tag)";
    } else {
      fname = "ONIX_BookProduct_3.1_reference.xsd";
      schema_label = "ONIX 3.1 BookProduct XSD (reference tags)";
    }
  } else {
    xmlFreeDoc(doc);
    return status_json("skipped", "", ns, {{0, "namespace '" + ns + "' is not an ONIX 3.0/3.1 namespace; no bundled schema applies"}}, "XSD_NS");
  }
  bool root_ok = xmlStrcmp(root->name, BAD_CAST "ONIXMessage") == 0 || (short_tag && xmlStrcmp(root->name, BAD_CAST "ONIXmessage") == 0);
  if (!root_ok) {
    xmlFreeDoc(doc);
    return status_json("skipped", schema_label, ns, {{0, "root element is not ONIXMessage; no BookProduct schema applies"}}, "XSD_ROOT");
  }

  std::string key = rel_dir + "/" + fname;
  xmlSchemaPtr schema = nullptr;
  {
    SchemaCache& cache = schema_cache();
    std::lock_guard<std::mutex> lk(cache.mu);
    auto it = cache.entries.find(key);
    if (it == cache.entries.end()) {
      SchemaEntry e;
      e.path = schema_root + "/" + rel_dir + "/" + fname;
      xmlSchemaParserCtxtPtr pctx = xmlSchemaNewParserCtxt(e.path.c_str());
      if (pctx) {
        xmlSchemaSetParserStructuredErrors(pctx, structured_err, &e.compile_errors);
        e.schema = xmlSchemaParse(pctx);
        xmlSchemaFreeParserCtxt(pctx);
      }
      it = cache.entries.emplace(key, std::move(e)).first;
    }
    if (!it->second.schema) {
      auto errs = it->second.compile_errors.errors;
      if (errs.empty()) errs.emplace_back(0, "could not compile schema " + it->second.path);
      std::string j = status_json("skipped", schema_label, ns, errs, "XSD_COMPILE");
      xmlFreeDoc(doc);
      return j;
    }
    schema = it->second.schema;
  }

  Collector col;
  xmlSchemaValidCtxtPtr vctx = xmlSchemaNewValidCtxt(schema);
  std::string result;
  if (!vctx) {
    result = status_json("skipped", schema_label, ns, {{0, "could not create schema validation context"}}, "XSD_CTX");
  } else {
    xmlSchemaSetValidStructuredErrors(vctx, structured_err, &col);
    int rc = xmlSchemaValidateDoc(vctx, doc);
    xmlSchemaFreeValidCtxt(vctx);
    if (rc == 0) {
      result = status_json("valid", schema_label, ns, {}, "");
    } else {
      if (col.errors.empty()) col.errors.emplace_back(0, "schema validator rejected the document");
      if (col.errors.size() > 25) col.errors.resize(25);
      result = status_json("invalid", schema_label, ns, col.errors, "XSD_INVALID");
    }
  }
  xmlFreeDoc(doc);
  return result;
}

}  // namespace bn
