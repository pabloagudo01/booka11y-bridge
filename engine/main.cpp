// booka11y — native CLI for BookA11y Bridge (ONIX 3.x <-> EPUB 3 accessibility cross-audit).
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif

#include "audit.hpp"
#include "common.hpp"
#include "json.hpp"
#include "xsd_native.hpp"

using namespace bn;

namespace {

const char* kVersion = "1.0.0";
const size_t kMaxOnix = 64u * 1024 * 1024;
const size_t kMaxEpub = 128u * 1024 * 1024;

void usage() {
  std::cout <<
      "booka11y " << kVersion << " — local ONIX <-> EPUB accessibility cross-audit\n\n"
      "Usage:\n"
      "  booka11y audit --onix FILE [--onix FILE ...] --epub FILE [--epub FILE ...] [options]\n"
      "  booka11y rules\n"
      "  booka11y version\n\n"
      "Options:\n"
      "  --format json|csv|sarif|html   output format (default: json)\n"
      "  -o, --out FILE                 write output to FILE instead of stdout\n"
      "  --pretty                       pretty-print JSON output\n"
      "  --no-xsd                       skip ONIX XSD validation\n"
      "  --xsd-json FILE                use a precomputed host XSD-result JSON (same bridge as the browser)\n"
      "  --schemas DIR                  directory containing onix30/ and onix31/ XSD folders\n"
      "  -h, --help                     show this help\n\n"
      "Exit codes: 0 = no BLOCK verdict, 1 = at least one audit verdict is BLOCK, 2 = usage/IO error.\n"
      "All processing is local; the CLI never opens a network connection.\n";
}

bool read_file(const std::string& path, std::string& out, size_t max_size, std::string& err) {
  std::ifstream f(path.c_str(), std::ios::binary);
  if (!f) {
    err = "cannot open file: " + path;
    return false;
  }
  std::ostringstream ss;
  ss << f.rdbuf();
  out = ss.str();
  if (out.size() > max_size) {
    err = "file exceeds size limit: " + path;
    return false;
  }
  return true;
}

std::string exe_dir() {
#ifdef __APPLE__
  char buf[4096];
  uint32_t sz = sizeof(buf);
  if (_NSGetExecutablePath(buf, &sz) == 0) {
    std::string p(buf);
    size_t s = p.find_last_of('/');
    return s == std::string::npos ? "." : p.substr(0, s);
  }
#endif
  return ".";
}

bool has_schema(const std::string& dir) {
  std::ifstream f((dir + "/onix30/ONIX_BookProduct_3.0_reference.xsd").c_str());
  return (bool)f;
}

std::string find_schemas(const std::string& arg, bool arg_given) {
  if (arg_given) return arg;
  const char* env = std::getenv("BOOKA11Y_SCHEMAS");
  if (env && *env) return env;
  std::string ed = exe_dir();
  std::vector<std::string> cands = {ed + "/schemas", ed + "/../schemas", ed + "/../share/booka11y/schemas", "./schemas",
                                    "./mvp_n_booka11y_bridge/schemas", "../schemas"};
  for (const auto& c : cands)
    if (has_schema(c)) return c;
  return "";
}

std::string html_escape(const std::string& s) {
  std::string o;
  for (char c : s) {
    switch (c) {
      case '&': o += "&amp;"; break;
      case '<': o += "&lt;"; break;
      case '>': o += "&gt;"; break;
      case '"': o += "&quot;"; break;
      default: o += c;
    }
  }
  return o;
}

std::string csv_field(const std::string& s) {
  bool q = false;
  for (char c : s)
    if (c == ',' || c == '"' || c == '\n' || c == '\r') q = true;
  if (!q) return s;
  std::string o = "\"";
  for (char c : s) {
    if (c == '"') o += "\"\"";
    else o += c;
  }
  o += "\"";
  return o;
}

void indent_out(std::string& o, int depth) {
  for (int i = 0; i < depth; ++i) o += "  ";
}

std::string num_to_string(double d) {
  if (std::isfinite(d) && d == std::floor(d) && std::fabs(d) < 9e15) return std::to_string((long long)d);
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.15g", d);
  return buf;
}

void pretty_value(const JValue& v, std::string& o, int depth) {
  switch (v.type) {
    case JValue::Null: o += "null"; break;
    case JValue::Bool: o += v.b ? "true" : "false"; break;
    case JValue::Num: o += num_to_string(v.num); break;
    case JValue::Str:
      o += '"';
      o += jesc(v.str);
      o += '"';
      break;
    case JValue::Arr: {
      if (v.arr.empty()) {
        o += "[]";
        break;
      }
      bool simple = true;
      for (const auto& x : v.arr)
        if (x.type == JValue::Arr || x.type == JValue::Obj) simple = false;
      if (simple) {
        o += '[';
        for (size_t i = 0; i < v.arr.size(); ++i) {
          if (i) o += ", ";
          pretty_value(v.arr[i], o, depth);
        }
        o += ']';
        break;
      }
      o += "[\n";
      for (size_t i = 0; i < v.arr.size(); ++i) {
        indent_out(o, depth + 1);
        pretty_value(v.arr[i], o, depth + 1);
        if (i + 1 < v.arr.size()) o += ',';
        o += '\n';
      }
      indent_out(o, depth);
      o += ']';
      break;
    }
    case JValue::Obj: {
      if (v.obj.empty()) {
        o += "{}";
        break;
      }
      o += "{\n";
      for (size_t i = 0; i < v.obj.size(); ++i) {
        indent_out(o, depth + 1);
        o += '"';
        o += jesc(v.obj[i].first);
        o += "\": ";
        pretty_value(v.obj[i].second, o, depth + 1);
        if (i + 1 < v.obj.size()) o += ',';
        o += '\n';
      }
      indent_out(o, depth);
      o += '}';
      break;
    }
  }
}

std::string pretty_json(const std::string& compact) {
  JValue v;
  std::string err;
  if (!json_parse(compact, v, err)) return compact;
  std::string o;
  pretty_value(v, o, 0);
  o += '\n';
  return o;
}

struct Run {
  std::string onix_file, epub_file, json;
};

std::string base_name(const std::string& p) {
  size_t s = p.find_last_of("/\\");
  return s == std::string::npos ? p : p.substr(s + 1);
}

const JValue* get_path(const JValue& v, std::initializer_list<const char*> keys) {
  const JValue* cur = &v;
  for (auto k : keys) {
    if (!cur || cur->type != JValue::Obj) return nullptr;
    cur = cur->get(k);
  }
  return cur;
}

std::string gstr(const JValue& v, const char* a, const char* b = nullptr, const char* c = nullptr) {
  const JValue* x = c ? get_path(v, {a, b, c}) : (b ? get_path(v, {a, b}) : get_path(v, {a}));
  return x && x->type == JValue::Str ? x->str : std::string();
}

std::string csv_report(const std::vector<Run>& runs, const std::vector<JValue>& docs) {
  std::string o = "audit,onix_file,epub_file,verdict,score,errors,warnings,infos,issue_id,severity,area,title,detail,suggestion\n";
  for (size_t i = 0; i < docs.size(); ++i) {
    const JValue& d = docs[i];
    std::string verdict = gstr(d, "summary", "verdict");
    std::string score = std::to_string((long long)(get_path(d, {"summary", "score"}) ? get_path(d, {"summary", "score"})->num : 0));
    std::string errs = std::to_string((long long)(get_path(d, {"summary", "errors"}) ? get_path(d, {"summary", "errors"})->num : 0));
    std::string warns = std::to_string((long long)(get_path(d, {"summary", "warnings"}) ? get_path(d, {"summary", "warnings"})->num : 0));
    std::string infos = std::to_string((long long)(get_path(d, {"summary", "infos"}) ? get_path(d, {"summary", "infos"})->num : 0));
    std::string pre = std::to_string(i) + "," + csv_field(runs[i].onix_file) + "," + csv_field(runs[i].epub_file) + "," + verdict + "," + score + "," +
                      errs + "," + warns + "," + infos + ",";
    const JValue* issues = d.get("issues");
    int rows = 0;
    if (issues && issues->type == JValue::Arr) {
      for (const JValue& is : issues->arr) {
        if (is.type != JValue::Obj) continue;
        o += pre + csv_field(is.s("id")) + "," + csv_field(is.s("severity")) + "," + csv_field(is.s("area")) + "," + csv_field(is.s("title")) + "," +
             csv_field(is.s("detail")) + "," + csv_field(is.s("suggestion")) + "\n";
        rows++;
      }
    }
    if (rows == 0) o += pre + "NONE,pass,,No findings,,,\n";
  }
  for (const auto& d : docs) {
    const JValue* lim = d.get("limits");
    if (lim && lim->type == JValue::Arr) {
      for (const auto& l : lim->arr)
        if (l.type == JValue::Str) {
          std::string t = l.str;
          for (auto& ch : t) if (ch == '\n' || ch == '\r') ch = ' ';
          o += "# limits: " + t + "\n";
        }
      break;
    }
  }
  return o;
}

std::string sarif_report(const std::vector<Run>& runs, const std::vector<JValue>& docs) {
  std::string o = "{\"$schema\":\"https://json.schemastore.org/sarif-2.1.0.json\",\"version\":\"2.1.0\",\"runs\":[{\"tool\":{\"driver\":{\"name\":\"BookA11y Bridge\",\"semanticVersion\":\"" + std::string(kVersion) +
                  "\",\"informationUri\":\"https://github.com/pabloagudo01/booka11y-bridge\",\"rules\":[";
  std::set<std::string> rule_ids;
  for (const auto& d : docs) {
    const JValue* issues = d.get("issues");
    if (issues && issues->type == JValue::Arr)
      for (const auto& is : issues->arr)
        if (is.type == JValue::Obj && !is.s("id").empty()) rule_ids.insert(is.s("id"));
  }
  bool first = true;
  for (const auto& id : rule_ids) {
    if (!first) o += ",";
    first = false;
    o += "{\"id\":" + jstr(id) + ",\"shortDescription\":{\"text\":" + jstr("BookA11y Bridge rule " + id) + "}}";
  }
  o += "]}},\"results\":[";
  bool rf = true;
  for (size_t i = 0; i < docs.size(); ++i) {
    const JValue& d = docs[i];
    const JValue* issues = d.get("issues");
    if (!issues || issues->type != JValue::Arr) continue;
    for (const auto& is : issues->arr) {
      if (is.type != JValue::Obj) continue;
      if (!rf) o += ",";
      rf = false;
      std::string sev = is.s("severity");
      std::string level = sev == "error" ? "error" : sev == "warning" ? "warning" : "note";
      std::string msg = is.s("title") + ": " + is.s("detail") + (is.s("suggestion").empty() ? "" : " Suggestion: " + is.s("suggestion"));
      o += "{\"ruleId\":" + jstr(is.s("id")) + ",\"level\":" + jstr(level) + ",\"message\":{\"text\":" + jstr(msg) +
           "},\"locations\":[{\"physicalLocation\":{\"artifactLocation\":{\"uri\":" + jstr(runs[i].epub_file) + "}}}],\"properties\":{\"audit\":" + std::to_string(i) +
           ",\"area\":" + jstr(is.s("area")) + ",\"onixFile\":" + jstr(runs[i].onix_file) + ",\"epubFile\":" + jstr(runs[i].epub_file) + ",\"suggestion\":" + jstr(is.s("suggestion")) + "}}";
    }
  }
  o += "]}]}";
  return o;
}

std::string html_report(const std::vector<Run>& runs, const std::vector<JValue>& docs) {
  std::string o;
  o += "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
       "<title>BookA11y Bridge — audit report</title><style>"
       "body{font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',Roboto,Helvetica,Arial,sans-serif;margin:0;background:#f6f7f9;color:#14181f;line-height:1.5}"
       "main{max-width:1100px;margin:0 auto;padding:32px 20px 60px}h1{font-size:26px;margin:0 0 4px}h2{font-size:19px;margin:34px 0 10px}"
       ".meta{color:#57606a;font-size:13px}.card{background:#fff;border:1px solid #d8dee4;border-radius:10px;padding:18px 20px;margin:14px 0}"
       ".badge{display:inline-block;padding:2px 10px;border-radius:999px;font-weight:700;font-size:12px;letter-spacing:.04em}"
       ".BLOCK{background:#ffebe9;color:#a40e26}.REVIEW{background:#fff8c5;color:#7d4e00}.CLEAR{background:#dafbe1;color:#116329}"
       "table{width:100%;border-collapse:collapse;font-size:13px;margin:10px 0}th,td{text-align:left;padding:7px 8px;border-bottom:1px solid #e6eaef;vertical-align:top}"
       "th{background:#f2f4f7;font-weight:600}code,pre{font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;font-size:12px}"
       "pre{background:#0d1117;color:#e6edf3;padding:12px 14px;border-radius:8px;overflow:auto;white-space:pre-wrap}"
       ".sev-error{color:#a40e26;font-weight:600}.sev-warning{color:#7d4e00;font-weight:600}.sev-info{color:#0969da}.muted{color:#57606a}"
       ".pill{display:inline-block;background:#eef2f6;border-radius:6px;padding:1px 7px;margin:1px 2px;font-size:12px}</style></head><body><main>";
  o += "<h1>BookA11y Bridge — ONIX ↔ EPUB accessibility cross-audit</h1><div class=\"meta\">Generated locally by booka11y " + std::string(kVersion) +
       " · EAA preflight only — not EPUBCheck, not Ace, not a legal certification.</div>";
  for (size_t i = 0; i < docs.size(); ++i) {
    const JValue& d = docs[i];
    std::string verdict = gstr(d, "summary", "verdict");
    long long score = (long long)(get_path(d, {"summary", "score"}) ? get_path(d, {"summary", "score"})->num : 0);
    long long errs = (long long)(get_path(d, {"summary", "errors"}) ? get_path(d, {"summary", "errors"})->num : 0);
    long long warns = (long long)(get_path(d, {"summary", "warnings"}) ? get_path(d, {"summary", "warnings"})->num : 0);
    long long infos = (long long)(get_path(d, {"summary", "infos"}) ? get_path(d, {"summary", "infos"})->num : 0);
    o += "<h2>Audit " + std::to_string(i + 1) + " <span class=\"badge " + html_escape(verdict) + "\">" + html_escape(verdict) + "</span></h2>";
    o += "<div class=\"card\"><div><b>ONIX:</b> <code>" + html_escape(runs[i].onix_file) + "</code><br><b>EPUB:</b> <code>" + html_escape(runs[i].epub_file) +
         "</code></div><div class=\"meta\">Score " + std::to_string(score) + "/100 · errors " + std::to_string(errs) + " · warnings " + std::to_string(warns) +
         " · notes " + std::to_string(infos) + " · ONIX " + html_escape(gstr(d, "onix", "release")) + " (" + html_escape(gstr(d, "onix", "format")) + ") · EPUB " +
         html_escape(gstr(d, "epub", "package_version")) + " · match: " + html_escape(gstr(d, "match", "status")) + "/" + html_escape(gstr(d, "match", "method")) +
         "</div></div>";
    o += "<h2>Findings</h2><div class=\"card\"><table><thead><tr><th>Severity</th><th>Rule</th><th>Finding</th><th>Evidence</th><th>Suggestion</th></tr></thead><tbody>";
    const JValue* issues = d.get("issues");
    bool any = false;
    if (issues && issues->type == JValue::Arr) {
      for (const JValue& is : issues->arr) {
        if (is.type != JValue::Obj) continue;
        any = true;
        std::string sev = is.s("severity");
        o += "<tr><td class=\"sev-" + html_escape(sev) + "\">" + html_escape(sev) + "</td><td><code>" + html_escape(is.s("id")) + "</code></td><td><b>" +
             html_escape(is.s("title")) + "</b><br><span class=\"muted\">" + html_escape(is.s("detail")) + "</span></td><td>";
        const JValue* ev = is.get("evidence");
        if (ev && ev->type == JValue::Arr)
          for (const auto& e : ev->arr)
            if (e.type == JValue::Str) o += "<div><code>" + html_escape(e.str) + "</code></div>";
        o += "</td><td>" + html_escape(is.s("suggestion")) + "</td></tr>";
      }
    }
    if (!any) o += "<tr><td colspan=\"5\">No findings.</td></tr>";
    o += "</tbody></table></div>";
    const JValue* matrix = d.get("matrix");
    if (matrix && matrix->type == JValue::Arr && !matrix->arr.empty()) {
      o += "<h2>Feature matrix</h2><div class=\"card\"><table><thead><tr><th>Feature</th><th>ONIX codes</th><th>EPUB values</th><th>Observed</th><th>Status</th><th>Detail</th></tr></thead><tbody>";
      for (const JValue& r : matrix->arr) {
        if (r.type != JValue::Obj) continue;
        auto join_arr = [&](const char* key) {
          std::string s;
          const JValue* a = r.get(key);
          if (a && a->type == JValue::Arr)
            for (size_t k = 0; k < a->arr.size(); ++k) {
              if (k) s += ", ";
              s += a->arr[k].str;
            }
          return s;
        };
        o += "<tr><td><b>" + html_escape(r.s("label")) + "</b></td><td>" + html_escape(join_arr("onix_codes")) + "</td><td>" + html_escape(join_arr("epub_values")) +
             "</td><td>" + html_escape(r.s("observed")) + "</td><td class=\"sev-" + html_escape(r.s("severity")) + "\">" + html_escape(r.s("status")) + "</td><td><code>" +
             html_escape(r.s("detail")) + "</code></td></tr>";
      }
      o += "</tbody></table></div>";
    }
    const JValue* repairs = d.get("repairs");
    if (repairs && repairs->type == JValue::Arr && !repairs->arr.empty()) {
      o += "<h2>Repair snippets</h2>";
      for (const JValue& rp : repairs->arr) {
        if (rp.type != JValue::Obj) continue;
        o += "<div class=\"card\"><b>" + html_escape(rp.s("target")) + " — " + html_escape(rp.s("title")) + "</b> <span class=\"pill\">" + html_escape(rp.s("safety")) +
             "</span><div class=\"muted\">" + html_escape(rp.s("rationale")) + "</div><pre>" + html_escape(rp.s("snippet")) + "</pre></div>";
      }
    }
    const JValue* lim = d.get("limits");
    if (lim && lim->type == JValue::Arr) {
      o += "<h2>Scope &amp; limits</h2><div class=\"card\"><ul>";
      for (const JValue& l : lim->arr)
        if (l.type == JValue::Str) o += "<li>" + html_escape(l.str) + "</li>";
      o += "</ul></div>";
    }
  }
  o += "<p class=\"meta\">BookA11y Bridge · local-first, zero-upload · generated without network access</p></main></body></html>";
  return o;
}

}  // namespace

int main(int argc, char** argv) {
  std::ios::sync_with_stdio(false);
  if (argc < 2) {
    usage();
    return 2;
  }
  std::string cmd = argv[1];
  if (cmd == "version" || cmd == "--version") {
    std::cout << "booka11y " << kVersion << " (engine " << engine_version() << ")\n";
    return 0;
  }
  if (cmd == "rules") {
    std::cout << pretty_json(rules_catalogue_json());
    return 0;
  }
  if (cmd == "help" || cmd == "--help" || cmd == "-h") {
    usage();
    return 0;
  }
  if (cmd != "audit") {
    std::cerr << "error: unknown command '" << cmd << "'\n\n";
    usage();
    return 2;
  }

  std::vector<std::string> onix_files, epub_files;
  std::string format = "json", out_path, schemas_arg, xsd_json_file;
  bool pretty = false, no_xsd = false, schemas_given = false;
  for (int i = 2; i < argc; ++i) {
    std::string a = argv[i];
    auto need = [&](const std::string& flag) -> std::string {
      if (i + 1 >= argc) {
        std::cerr << "error: " << flag << " requires a value\n";
        std::exit(2);
      }
      return argv[++i];
    };
    if (a == "--onix") onix_files.push_back(need(a));
    else if (a == "--epub") epub_files.push_back(need(a));
    else if (a == "--format") format = lower(need(a));
    else if (a == "-o" || a == "--out") out_path = need(a);
    else if (a == "--pretty") pretty = true;
    else if (a == "--no-xsd") no_xsd = true;
    else if (a == "--xsd-json") xsd_json_file = need(a);
    else if (a == "--schemas") {
      schemas_arg = need(a);
      schemas_given = true;
    } else if (a == "-h" || a == "--help") {
      usage();
      return 0;
    } else {
      std::cerr << "error: unknown option '" << a << "'\n";
      return 2;
    }
  }
  if (onix_files.empty() || epub_files.empty()) {
    std::cerr << "error: at least one --onix and one --epub file are required\n";
    return 2;
  }
  if (format != "json" && format != "csv" && format != "sarif" && format != "html") {
    std::cerr << "error: unsupported format '" << format << "' (use json, csv, sarif or html)\n";
    return 2;
  }
  std::string schemas = find_schemas(schemas_arg, schemas_given);
  std::string xsd_json_override;
  if (!xsd_json_file.empty()) {
    std::string xerr;
    if (!read_file(xsd_json_file, xsd_json_override, 8u * 1024u * 1024u, xerr)) {
      std::cerr << "error: " << xerr << "\n";
      return 2;
    }
  }
  if (xsd_json_override.empty() && !no_xsd && schemas.empty()) {
    std::cerr << "warning: ONIX XSD schemas not found (use --schemas DIR); XSD validation will be reported as not run\n";
  }

  std::vector<Run> runs;
  std::vector<JValue> docs;
  for (const auto& of : onix_files) {
    std::string oxml, err;
    if (!read_file(of, oxml, kMaxOnix, err)) {
      std::cerr << "error: " << err << "\n";
      return 2;
    }
    bool xsd_enabled = xsd_json_override.empty() && !no_xsd && !schemas.empty();
    std::string xsd_json = !xsd_json_override.empty()
                               ? xsd_json_override
                               : (xsd_enabled ? xsd_validate_onix_native(oxml, schemas, true)
                                              : std::string("{\"items\":[{\"index\":0,\"status\":\"not_run\",\"schema\":\"\",\"engine\":\"\",\"namespace\":\"\",\"errors\":[]}]}"));
    XsdSet xset;
    parse_xsd_set(xsd_json, xset);
    for (const auto& ef : epub_files) {
      std::string ezip, eerr;
      if (!read_file(ef, ezip, kMaxEpub, eerr)) {
        std::cerr << "error: " << eerr << "\n";
        return 2;
      }
      Run r;
      r.onix_file = of;
      r.epub_file = ef;
      r.json = audit_to_json(oxml, ezip, &xset);
      JValue doc;
      std::string jerr;
      if (!json_parse(r.json, doc, jerr)) {
        std::cerr << "internal error: engine produced invalid JSON: " << jerr << "\n";
        return 2;
      }
      runs.push_back(std::move(r));
      docs.push_back(std::move(doc));
    }
  }

  std::string output;
  int exit_code = 0;
  for (const auto& d : docs) {
    if (gstr(d, "summary", "verdict") == "BLOCK") exit_code = 1;
  }
  if (format == "json") {
    if (runs.size() == 1 && !pretty) output = runs[0].json;
    else if (runs.size() == 1) output = pretty_json(runs[0].json);
    else {
      std::string o = "{\"schema\":\"booka11y-bridge/portfolio/1.0\",\"tool\":\"booka11y-cli/" + std::string(kVersion) + "\",\"audits\":[";
      for (size_t i = 0; i < runs.size(); ++i) {
        if (i) o += ",";
        o += runs[i].json;
      }
      o += "]}";
      output = pretty ? pretty_json(o) : o;
    }
  } else if (format == "csv") {
    output = csv_report(runs, docs);
  } else if (format == "sarif") {
    output = sarif_report(runs, docs);
  } else {
    output = html_report(runs, docs);
  }

  if (out_path.empty() || out_path == "-") {
    std::cout << output;
    if (!output.empty() && output.back() != '\n') std::cout << "\n";
  } else {
    std::ofstream f(out_path.c_str(), std::ios::binary);
    if (!f) {
      std::cerr << "error: cannot write " << out_path << "\n";
      return 2;
    }
    f << output;
    if (!output.empty() && output.back() != '\n') f << "\n";
  }
  return exit_code;
}
