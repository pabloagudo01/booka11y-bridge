// BookA11y Bridge audit engine: ONIX 3.0/3.1 <-> EPUB 3 accessibility cross-audit.
// Deterministic: the same inputs always produce byte-identical JSON.
#include "audit.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>

#include "common.hpp"
#include "dom.hpp"
#include "epub.hpp"
#include "json.hpp"
#include "onix.hpp"

namespace bn {

const char* engine_version() { return "1.0.0"; }

// ---------------------------------------------------------------- XSD input

bool parse_xsd_set(const std::string& json, XsdSet& out) {
  out = XsdSet();
  if (json.empty()) return true;
  JValue root;
  std::string err;
  if (!json_parse(json, root, err)) {
    out.parse_error = "invalid XSD result JSON: " + err;
    return false;
  }
  const JValue* items = root.get("items");
  if (!items || items->type != JValue::Arr) {
    out.parse_error = "XSD result JSON has no 'items' array";
    return false;
  }
  for (const JValue& it : items->arr) {
    if (it.type != JValue::Obj) continue;
    XsdResult r;
    r.index = (int)it.n("index", 0);
    r.status = it.s("status", "not_run");
    // Host XSD result is untrusted input: only four statuses are meaningful, and a "valid" claim that
    // carries validator diagnostics is treated as invalid (fail closed).
    if (r.status != "valid" && r.status != "invalid" && r.status != "skipped" && r.status != "not_run")
      r.status = "not_run";
    r.schema = it.s("schema", "");
    r.engine = it.s("engine", "");
    r.ns = it.s("namespace", "");
    const JValue* errs = it.get("errors");
    if (errs && errs->type == JValue::Arr) {
      for (const JValue& e : errs->arr) {
        if (e.type != JValue::Obj) continue;
        XsdError xe;
        xe.line = (int)e.n("line", 0);
        xe.code = e.s("code", "");
        xe.message = e.s("message", "");
        r.errors.push_back(xe);
      }
    }
    if (r.status == "valid" && !r.errors.empty()) r.status = "invalid";
    out.items.push_back(r);
  }
  return true;
}

// ---------------------------------------------------------------- JSON writer

namespace {

struct W {
  std::string o;
  void raw(const std::string& s) { o += s; }
  void ch(char c) { o += c; }
  void key(const char* k) {
    o += '"';
    o += jesc(k);
    o += "\":";
  }
  void s(const std::string& v) {
    o += '"';
    o += jesc(v);
    o += '"';
  }
  void n(long long v) { o += std::to_string(v); }
  void b(bool v) { o += v ? "true" : "false"; }
  void arr(const std::vector<std::string>& v) {
    o += '[';
    for (size_t i = 0; i < v.size(); ++i) {
      if (i) o += ',';
      s(v[i]);
    }
    o += ']';
  }
  void kv(const char* k, const std::string& v) {
    key(k);
    s(v);
  }
  void kn(const char* k, long long v) {
    key(k);
    n(v);
  }
  void kb(const char* k, bool v) {
    key(k);
    b(v);
  }
  void ka(const char* k, const std::vector<std::string>& v) {
    key(k);
    arr(v);
  }
};

void add_issue(std::vector<Issue>& v, const std::string& id, const std::string& sev, const std::string& area,
               const std::string& title, const std::string& detail, const std::string& suggestion,
               std::vector<std::string> evidence = {}) {
  Issue i;
  i.id = id;
  i.severity = sev;
  i.area = area;
  i.title = title;
  i.detail = detail;
  i.suggestion = suggestion;
  i.evidence = std::move(evidence);
  v.push_back(std::move(i));
}

std::string or_none(const std::string& s) { return s.empty() ? std::string("(none)") : s; }

std::string codes_with_labels(const std::vector<std::string>& codes) {
  std::string o;
  for (size_t i = 0; i < codes.size(); ++i) {
    if (i) o += "; ";
    o += codes[i] + " (" + list196_label(codes[i]) + ")";
  }
  return o;
}

// ---------------------------------------------------------------- cross tables

enum class Obs { Yes, Partial, No, Na, Unknown };

const char* obs_word(Obs o) {
  switch (o) {
    case Obs::Yes: return "yes";
    case Obs::Partial: return "partial";
    case Obs::No: return "no";
    case Obs::Na: return "na";
    default: return "unknown";
  }
}

struct RowDef {
  const char* key;
  const char* label;
  std::vector<std::string> onix;
  std::vector<std::string> epub;
  const char* obs_kind;  // "" = declared-only
};

std::vector<RowDef> row_defs() {
  return {
      {"tableOfContents", "Table of contents navigation", {"11"}, {"tableOfContents"}, "toc"},
      {"readingOrder", "Single logical reading order", {"13"}, {"readingOrder"}, "reading"},
      {"alternativeText", "Short alternative textual descriptions", {"14"}, {"alternativeText"}, "alt"},
      {"MathML", "Accessible math content as MathML", {"17"}, {"MathML"}, "mathml"},
      {"printPageNumbers", "Print-equivalent page numbering", {"19"}, {"printPageNumbers", "pageBreakMarkers"}, "pagebreaks"},
      {"pageNavigation", "Page list navigation", {"41"}, {"pageNavigation"}, "pagelist"},
      {"synchronizedAudioText", "Synchronized pre-recorded audio", {"20"}, {"synchronizedAudioText"}, "sync"},
      {"languageTagging", "Language tagging provided", {"22"}, {}, "lang"},
      {"structuralNavigation", "Next / Previous structural navigation", {"29"}, {"structuralNavigation"}, "headings"},
      {"ARIA", "ARIA roles provided", {"30"}, {"ARIA"}, "aria"},
      {"landmarkNavigation", "Landmark navigation", {"32"}, {}, "landmarks"},
      {"displayTransformability", "Appearance of all textual content can be modified", {"36"}, {"displayTransformability"}, "display"},
      // declared-only rows (no reliable package-level observation)
      {"index", "Index navigation", {"12"}, {"index"}, ""},
      {"longDescription", "Full alternative textual descriptions", {"15"}, {"longDescription"}, ""},
      {"describedMath", "Described math content", {"53"}, {"describedMath"}, ""},
      {"highContrastDisplay", "High contrast between text and background", {"26", "37"}, {"highContrastDisplay"}, ""},
      {"highContrastAudio", "High contrast foreground / background audio", {"27"}, {"highContrastAudio"}, ""},
      {"audioDescription", "Full alternative audio descriptions", {"28"}, {"audioDescription"}, ""},
      {"ttsMarkup", "Text-to-speech hinting provided", {"21"}, {"ttsMarkup"}, ""},
      {"transcript", "Transcript available", {}, {"transcript"}, ""},
  };
}

struct RowResult {
  RowDef def;
  bool onix_claims = false;
  bool epub_declares = false;
  Obs observed = Obs::Unknown;
  std::string status;
  std::string severity;
  std::string detail;
};

Obs observe_kind(const std::string& kind, const EpubParse& e, bool content_complete) {
  const EpubObserved& o = e.obs;
  if (kind == "toc") return o.toc ? Obs::Yes : Obs::No;
  if (kind == "reading") {
    if (e.spine_count == 0) return Obs::No;
    if (o.spine_missing > 0) return Obs::Partial;
    if (o.xhtml_docs == 0) return Obs::Na;
    if (o.xhtml_parsed < o.xhtml_docs) return Obs::Partial;
    return Obs::Yes;
  }
  if (kind == "alt") {
    if (!content_complete) return Obs::Unknown;
    if (o.images_total == 0) return Obs::Na;
    return o.images_missing_alt == 0 ? Obs::Yes : Obs::No;
  }
  if (kind == "mathml") {
    if (!content_complete) return Obs::Unknown;
    return o.mathml > 0 ? Obs::Yes : Obs::No;
  }
  if (kind == "pagebreaks") {
    if (!content_complete && !o.page_list) return Obs::Unknown;
    return (o.pagebreaks > 0 || o.page_list) ? Obs::Yes : Obs::No;
  }
  if (kind == "pagelist") return o.page_list ? Obs::Yes : Obs::No;
  if (kind == "sync") {
    if (!content_complete) return Obs::Unknown;
    if (o.smil_overlays > 0 && (e.audio > 0 || o.audio_elements > 0)) return Obs::Yes;
    if (o.smil_overlays > 0) return Obs::Partial;
    return Obs::No;
  }
  if (kind == "lang") {
    if (!content_complete) return Obs::Unknown;
    if (o.xhtml_parsed == 0) return Obs::Na;
    if (o.docs_with_lang == o.xhtml_parsed) return Obs::Yes;
    if (o.docs_with_lang == 0) return Obs::No;
    return Obs::Partial;
  }
  if (kind == "headings") {
    if (!content_complete) return Obs::Unknown;
    if (o.xhtml_parsed == 0) return Obs::Na;
    return o.headings > 0 ? Obs::Yes : Obs::No;
  }
  if (kind == "aria") {
    if (!content_complete) return Obs::Unknown;
    return (o.aria_attrs + o.elements_with_role) > 0 ? Obs::Yes : Obs::No;
  }
  if (kind == "landmarks") return o.landmarks ? Obs::Yes : Obs::No;
  if (kind == "display") {
    if (o.fixed_layout || o.viewport_blocks_zoom) return Obs::No;
    return Obs::Yes;
  }
  return Obs::Unknown;
}

std::string obs_detail(const std::string& kind, const EpubParse& e, Obs o) {
  const EpubObserved& x = e.obs;
  std::string base = std::string("observed=") + obs_word(o);
  if (kind == "toc") return base + (x.toc ? " (table of contents found via " + x.toc_source + ")" : " (no table of contents nav or NCX navMap)");
  if (kind == "reading") return base + " (spine items=" + std::to_string(e.spine_count) + ", missing=" + std::to_string(x.spine_missing) + ", XHTML parsed " + std::to_string(x.xhtml_parsed) + "/" + std::to_string(x.xhtml_docs) + ")";
  if (kind == "alt") return base + " (images=" + std::to_string(x.images_total) + ", with alt=" + std::to_string(x.images_with_alt) + ", decorative=" + std::to_string(x.images_decorative) + ", missing alt=" + std::to_string(x.images_missing_alt) + ")";
  if (kind == "mathml") return base + " (MathML elements=" + std::to_string(x.mathml) + ")";
  if (kind == "pagebreaks") return base + " (page-list nav=" + std::string(x.page_list ? "yes" : "no") + ", pagebreak markers=" + std::to_string(x.pagebreaks) + ")";
  if (kind == "pagelist") return base + " (page-list nav=" + std::string(x.page_list ? "yes" : "no") + ", links=" + std::to_string(x.page_list_links) + ")";
  if (kind == "sync") return base + " (SMIL items=" + std::to_string(x.smil_overlays) + ", audio items=" + std::to_string(e.audio) + ", audio elements=" + std::to_string(x.audio_elements) + ")";
  if (kind == "lang") return base + " (content documents with lang=" + std::to_string(x.docs_with_lang) + "/" + std::to_string(x.xhtml_parsed) + ")";
  if (kind == "headings") return base + " (headings=" + std::to_string(x.headings) + ", max depth=" + std::to_string(x.heading_max_depth) + ")";
  if (kind == "aria") return base + " (aria-* attributes=" + std::to_string(x.aria_attrs) + ", role attributes=" + std::to_string(x.elements_with_role) + ")";
  if (kind == "landmarks") return base + (x.landmarks ? " (nav landmarks found)" : " (no nav landmarks)");
  if (kind == "display") return base + " (fixed-layout=" + std::string(x.fixed_layout ? "yes" : "no") + ", viewport blocks zoom=" + std::string(x.viewport_blocks_zoom ? "yes" : "no") + ")";
  return base;
}

std::string pff_snippet(const std::string& type, const std::string& value, bool short_tag = false) {
  if (short_tag)
    return "<!-- short-tag ONIX: insert inside <descriptivedetail> -->\n<productformfeature>\n  <b334>" + type +
           "</b334>\n  <b335>" + value + "</b335>\n</productformfeature>";
  return "<ProductFormFeature>\n  <ProductFormFeatureType>" + type + "</ProductFormFeatureType>\n  <ProductFormFeatureValue>" +
         value + "</ProductFormFeatureValue>\n</ProductFormFeature>";
}

// ---------------------------------------------------------------- hazards

std::vector<std::string> split_csv(const std::string& s);

std::string hazard_state_onix(const std::vector<std::string>& codes) {
  // returns comma-separated state per hazard type
  auto has = [&](std::initializer_list<const char*> l) {
    for (auto c : l)
      if (contains(codes, c)) return true;
    return false;
  };
  std::string o;
  o += has({"13"}) ? "present" : has({"14"}) ? "absent" : has({"24"}) ? "unknown" : "unstated";
  o += ",";
  o += has({"15"}) ? "present" : has({"16"}) ? "absent" : has({"25"}) ? "unknown" : "unstated";
  o += ",";
  o += has({"17"}) ? "present" : has({"18"}) ? "absent" : has({"26"}) ? "unknown" : "unstated";
  if (contains(codes, "00")) {
    // List 143 code 00 = no known hazards or warnings; fill only the types not explicitly stated.
    auto fill = [](std::string& st) {
      if (st == "unstated") st = "absent";
    };
    auto parts = split_csv(o);
    for (auto& p : parts) fill(p);
    o = parts[0] + "," + parts[1] + "," + parts[2];
  }
  return o;
}

std::string hazard_state_epub(const std::vector<std::string>& vals) {
  auto has = [&](std::initializer_list<const char*> l) {
    for (auto c : l)
      if (contains(vals, c)) return true;
    return false;
  };
  bool none = contains(vals, "none");
  std::string o;
  if (none || has({"noFlashingHazard"})) o += "absent";
  else if (has({"flashing"})) o += "present";
  else if (has({"unknownFlashingHazard"})) o += "unknown";
  else o += "unstated";
  o += ",";
  if (none || has({"noSoundHazard"})) o += "absent";
  else if (has({"sound"})) o += "present";
  else if (has({"unknownSoundHazard"})) o += "unknown";
  else o += "unstated";
  o += ",";
  if (none || has({"noMotionSimulationHazard"})) o += "absent";
  else if (has({"motionSimulation"})) o += "present";
  else if (has({"unknownMotionSimulationHazard", "unknownMotionSimultationHazard"})) o += "unknown";
  else o += "unstated";
  return o;
}

std::vector<std::string> split_csv(const std::string& s) {
  std::vector<std::string> out;
  std::string cur;
  for (char c : s) {
    if (c == ',') {
      out.push_back(cur);
      cur.clear();
    } else {
      cur += c;
    }
  }
  out.push_back(cur);
  return out;
}

bool epub_hazards_all_absent(const std::vector<std::string>& vals) {
  if (vals.empty()) return false;
  static const std::set<std::string> ok = {"none", "noFlashingHazard", "noSoundHazard", "noMotionSimulationHazard"};
  for (const auto& v : vals)
    if (!ok.count(v)) return false;
  return true;
}

// ---------------------------------------------------------------- vocabularies

const std::set<std::string>& access_mode_values() {
  static const std::set<std::string> v = {"auditory", "tactile", "textual", "visual", "chartOnVisual", "chemOnVisual", "colorDependent",
                                          "diagramOnVisual", "mathOnVisual", "musicOnVisual", "textOnVisual"};
  return v;
}
const std::set<std::string>& feature_values() {
  static const std::set<std::string> v = {
      "annotations", "ARIA", "bookmarks", "index", "printPageNumbers", "pageBreakMarkers", "pageNavigation", "readingOrder",
      "structuralNavigation", "tableOfContents", "taggedPDF", "alternativeText", "audioDescription", "captions", "closedCaptions",
      "describedMath", "longDescription", "openCaptions", "signLanguage", "transcript", "displayTransformability",
      "displayTransformability/font-size", "displayTransformability/font-family", "displayTransformability/line-height",
      "displayTransformability/word-spacing", "displayTransformability/letter-spacing", "displayTransformability/color",
      "displayTransformability/background-color", "synchronizedAudioText", "timingControl", "unlocked", "ChemML", "latex",
      "latex-chemistry", "MathML", "MathML-chemistry", "ttsMarkup", "highContrastAudio", "highContrastAudio/noBackground",
      "highContrastAudio/reducedBackground", "highContrastAudio/switchableBackground", "highContrastDisplay", "largePrint", "braille",
      "tactileGraphic", "tactileObject", "fullRubyAnnotations", "horizontalWriting", "rubyAnnotations", "verticalWriting",
      "withAdditionalWordSegmentation", "withoutAdditionalWordSegmentation", "none", "unknown"};
  return v;
}
const std::set<std::string>& hazard_values() {
  static const std::set<std::string> v = {"flashing", "motionSimulation", "sound", "none", "noFlashingHazard", "noMotionSimulationHazard",
                                          "noSoundHazard", "unknown", "unknownFlashingHazard", "unknownMotionSimulationHazard",
                                          "unknownSoundHazard"};
  return v;
}
const std::set<std::string>& api_values() {
  static const std::set<std::string> v = {"AndroidAccessibility", "ARIA", "ATK", "AT-SPI", "FuchsiaAccessibility", "iAccessible2",
                                          "iOSAccessibility", "JavaAccessibility", "MacOSXAccessibility", "MSAA", "NSAccessibility",
                                          "UIAccessibility", "UIAutomation"};
  return v;
}
const std::set<std::string>& control_values() {
  static const std::set<std::string> v = {"fullKeyboardControl", "fullMouseControl", "fullSwitchControl", "fullTouchControl",
                                          "fullVideoControl", "fullVoiceControl"};
  return v;
}

// ---------------------------------------------------------------- report

std::string build_report(const std::string& onix_xml, const std::string& epub_zip, const XsdSet* xsd) {
  W w;
  std::vector<Issue> issues;
  std::vector<RowResult> rows;
  std::vector<std::string> limits = {
      "EAA preflight only: this audit is not EPUBCheck, not Ace, not a legal accessibility certification and not a substitute for manual assistive-technology testing.",
      "Does not validate the OCF container (for example the mimetype entry or the full container.xml/OCF structure); it only reads what it needs to locate the OPF. It does not replace EPUBCheck, DAISY Ace or legal certification.",
      "XSD validation covers ONIX 3.0.8 and 3.1.3 BookProduct messages (reference and short tag) and is executed by libxml2; the cross-audit itself works on the parsed ONIX message.",
      "EPUB content observation covers spine XHTML documents: img alt text, headings, MathML, nav toc/landmarks/page-list, pagebreak markers, ARIA attributes, SMIL media overlays, audio/video items, fixed-layout and viewport settings.",
      "Absence of a feature is only asserted when every spine content document parsed cleanly; unparseable documents downgrade absence claims to 'not verified'.",
      "Non-observable claims (extended descriptions, contrast, TTS hinting, transcripts, audio descriptions, math descriptions and similar) are compared as metadata declarations only and reported as unverified.",
      "ONIX accessibility features carried outside List 196 / ProductFormFeatureType 09 and hazards carried outside type 12 / List 143 are not cross-checked.",
      "Repair snippets are generated only from verified observed facts or by aligning one file to an explicit statement in the other; every snippet must be reviewed before publication.",
  };
  (void)limits;

  // ---- ONIX ----
  OnixParse onp;
  bool onix_ok = parse_onix(onix_xml, onp);
  if (!onix_ok) {
    add_issue(issues, "ONIX_XML_PARSE", "error", "onix", "ONIX message is not well-formed XML",
              onp.error + " (line " + std::to_string(onp.line) + ", column " + std::to_string(onp.col) + ")",
              "Fix the XML syntax error and re-run the audit.");
  } else {
    if (onp.release != "3.0" && onp.release != "3.1") {
      add_issue(issues, "ONIX_VERSION_UNSUPPORTED", "error", "onix", "Unsupported ONIX release",
                "ONIXMessage/@release is '" + or_none(onp.release) + "'; only ONIX 3.0 and 3.1 BookProduct messages are supported.",
                "Provide an ONIX 3.0 or 3.1 message.");
    }
    if (onp.products.empty()) {
      add_issue(issues, "ONIX_NO_PRODUCTS", "error", "onix", "ONIX message contains no <Product>",
                "No Product elements were found under ONIXMessage.", "Include at least one Product record.");
    }
    // XSD result
    const XsdResult* xr = nullptr;
    if (xsd) {
      for (const auto& it : xsd->items)
        if (it.index == 0) xr = &it;
      if (!xsd->parse_error.empty()) {
        add_issue(issues, "ONIX_XSD_NOT_RUN", "info", "onix", "XSD validation result could not be read", xsd->parse_error,
                  "Check the host XSD bridge.");
      }
    }
    if (xr) {
      if (xr->status == "invalid") {
        std::vector<std::string> ev;
        for (size_t i = 0; i < xr->errors.size() && i < 8; ++i)
          ev.push_back("line " + std::to_string(xr->errors[i].line) + ": " + xr->errors[i].message);
        if (xr->errors.empty()) ev.push_back("schema validator reported failure without diagnostics");
        add_issue(issues, "ONIX_XSD_INVALID", "error", "onix", "ONIX message fails XSD validation",
                  "The message does not validate against " + or_none(xr->schema) + " (" + or_none(xr->engine) + "); " +
                      std::to_string(xr->errors.size()) + " validator error(s).",
                  "Correct the invalid elements or values reported by the schema validator, or validate the ONIX release/tag format.", ev);
      } else if (xr->status == "skipped") {
        add_issue(issues, "ONIX_XSD_SKIPPED", "warning", "onix", "XSD validation was skipped",
                  xr->errors.empty() ? "The validator could not match this ONIX namespace/release to a bundled schema."
                                     : xr->errors[0].message,
                  "Use the ONIX 3.0 or 3.1 reference or short-tag namespace.");
      } else if (xr->status != "valid") {
        add_issue(issues, "ONIX_XSD_NOT_RUN", "info", "onix", "XSD validation was not run",
                  "No schema validation result was supplied for this ONIX message.", "Run the CLI with --xsd or use the web app, which always validates.");
      }
    } else if (!xsd || (xsd->items.empty() && xsd->parse_error.empty())) {
      add_issue(issues, "ONIX_XSD_NOT_RUN", "info", "onix", "XSD validation was not run",
                "No schema validation result was supplied for this ONIX message.", "Run the CLI with XSD validation enabled or use the web app, which always validates.");
    }

    // product-level aggregation
    std::vector<std::string> ev_no_a11y, ev_unknown_code, ev_bad_hazard, ev_no_cert, ev_no_date, ev_exc_conflict,
        ev_dup_feature, ev_bad_isbn, ev_empty_summary, ev_pdf_on_epub;
    std::vector<std::string> running_feature_codes;  // all valid feature codes across products (for catalogue?)
    (void)running_feature_codes;
    for (size_t pi = 0; pi < onp.products.size(); ++pi) {
      const OnixProduct& p = onp.products[pi];
      std::string who = "Product[" + std::to_string(pi) + "] " + (p.record_reference.empty() ? p.title : p.record_reference) + " (" + or_none(p.title) + ")";
      bool annotated = !p.a11y_codes.empty() || p.has_hazard_type12 || !p.hazards.empty();
      if (!annotated) ev_no_a11y.push_back(who + ": no ProductFormFeature type 09 accessibility codes");
      std::set<std::string> unknown;
      for (const auto& c : p.a11y_codes)
        if (!is_valid_list196(c)) unknown.insert(c);
      for (const auto& c : unknown) ev_unknown_code.push_back(who + ": List 196 code '" + c + "' is not in ONIX 3.0.8/3.1.3 Issue 75");
      for (const auto& h : p.hazards)
        if (!is_a11y_hazard_code(h))
          ev_bad_hazard.push_back(who + ": type 12 value '" + h + "' is not an accessibility hazard code (List 143: 00, 13-18, 24-26)");
      if (p.a11y_codes.size() > 1 || !p.a11y_codes.empty()) {
        std::map<std::string, int> cnt;
        for (const auto& f : p.pffs)
          if (f.type == "09") cnt[f.value]++;
        for (const auto& kv : cnt)
          if (kv.second > 1) ev_dup_feature.push_back(who + ": List 196 code " + kv.first + " appears " + std::to_string(kv.second) + " times");
      }
      bool has_epub_conformance = false;
      for (const auto& c : p.conformance)
        if (c != "05" && c != "06" && c != "01") has_epub_conformance = true;
      bool conformance_claim = has_epub_conformance || !p.wcag_levels.empty() || !p.wcag_versions.empty();
      if (conformance_claim) {
        if (p.certifier.empty()) ev_no_cert.push_back(who + ": conformance codes " + join(p.conformance, ",") + " / WCAG codes without type 09 code 90 (certifier)");
        if (p.assessment_date.empty()) ev_no_date.push_back(who + ": conformance claim without type 09 code 91 (assessment date)");
      }
      if (!p.exemptions.empty() && !p.conformance.empty())
        ev_exc_conflict.push_back(who + ": EAA exception code(s) " + join(p.exemptions, ",") + " combined with conformance code(s) " + join(p.conformance, ","));
      if (p.isbns_raw.size() > p.isbns.size())
        ev_bad_isbn.push_back(who + ": ISBN-like identifier(s) " + join(p.isbns_raw, ", ") + " failed checksum/normalisation");
      if (p.has_summary && p.summary.empty()) ev_empty_summary.push_back(who + ": List 196 code 00 without ProductFormFeatureDescription");
      for (const auto& c : p.conformance)
        if ((c == "05" || c == "06") && (p.product_form == "EB" || p.product_form == "EA" || p.product_form == "EC"))
          ev_pdf_on_epub.push_back(who + ": PDF/UA code " + c + " on an EPUB product form " + p.product_form);
    }
    auto push_agg = [&](const std::string& id, const std::string& sev, const std::string& title, const std::string& detail,
                        const std::string& suggestion, std::vector<std::string>& ev) {
      if (ev.empty()) return;
      if (ev.size() > 12) {
        std::vector<std::string> trimmed(ev.begin(), ev.begin() + 12);
        trimmed.push_back("... and " + std::to_string(ev.size() - 12) + " more");
        ev = trimmed;
      }
      add_issue(issues, id, sev, "onix", title, detail, suggestion, ev);
    };
    push_agg("ONIX_NO_A11Y_CODE", "warning", "ONIX product(s) lack List 196 accessibility metadata",
             "No ProductFormFeature type 09 accessibility codes were found for one or more products; EDItEUR notes that absence means accessibility has not been described.",
             "Add List 196 accessibility codes (or code 08 if not yet assessed) for every product.", ev_no_a11y);
    push_agg("ONIX_UNKNOWN_A11Y_CODE", "error", "Unknown ONIX accessibility code(s) in List 196",
             "ProductFormFeatureValue under ProductFormFeatureType 09 must be a List 196 code from ONIX 3.0.8/3.1.3 (Issue 75).",
             "Replace each unknown code with a valid List 196 code.", ev_unknown_code);
    push_agg("ONIX_INVALID_HAZARD_CODE", "error", "Value in ProductFormFeatureType 12 is not an accessibility hazard code",
             "ProductFormFeatureType 12 is shared with physical-product warnings; accessibility hazards must use List 143 codes 00, 13-18 or 24-26.",
             "Use only List 143 hazard codes 00, 13-18, 24-26 for digital accessibility hazards.", ev_bad_hazard);
    push_agg("ONIX_CONFORMANCE_WITHOUT_CERTIFIER", "warning", "Conformance claim has no certifier",
             "Accessibility conformance is asserted without List 196 code 90 (compliance certification by name).",
             "Add code 90 with the certifier name, or remove the conformance claim.", ev_no_cert);
    push_agg("ONIX_CONFORMANCE_WITHOUT_DATE", "info", "Conformance claim has no assessment date",
             "List 196 code 91 (latest accessibility assessment date, YYYYMMDD) is missing.", "Add code 91 with the assessment date.", ev_no_date);
    push_agg("ONIX_EAA_EXCEPTION_CONFLICT", "warning", "EAA exception combined with a conformance claim",
             "A product cannot simultaneously claim an EAA exception and conformance to an accessibility specification in accessibility metadata.",
             "Remove either the EAA exception codes (75-77) or the conformance claim.", ev_exc_conflict);
    push_agg("ONIX_DUPLICATE_FEATURE", "info", "Duplicate List 196 code in the same product", "The same accessibility code is repeated.",
             "Keep a single occurrence of each code.", ev_dup_feature);
    push_agg("ONIX_ISBN_INVALID", "warning", "ONIX ISBN-like identifier failed validation",
             "An ISBN-10/ISBN-13 identifier has an invalid checksum or length and cannot be used for matching.",
             "Correct the ProductIdentifier value or remove the invalid identifier.", ev_bad_isbn);
    push_agg("ONIX_SUMMARY_EMPTY", "warning", "Accessibility summary code 00 has no description",
             "List 196 code 00 requires ProductFormFeatureDescription to carry the summary text or URL.", "Add the summary text or URL.", ev_empty_summary);
    push_agg("ONIX_PDF_CONFORMANCE_ON_EPUB", "warning", "PDF/UA conformance code on an EPUB product",
             "List 196 codes 05/06 describe PDF/UA conformance, not EPUB accessibility conformance.", "Use codes 02/03/04 (with 80-86) for EPUB conformance.", ev_pdf_on_epub);
  }

  // ---- EPUB ----
  EpubParse ep;
  bool epub_ok = analyze_epub(epub_zip, ep);
  if (!epub_ok) {
    add_issue(issues, "EPUB_PACKAGE_INVALID", "error", "epub", "EPUB container could not be analysed",
              ep.ok ? "" : or_none(ep.error) + (ep.zip_ok ? "" : " (container is not a readable ZIP archive)"),
              "Provide a valid EPUB 3 publication; run EPUBCheck to diagnose packaging errors.");
  } else {
    if (!ep.package_version.empty() && ep.package_version[0] != '3') {
      add_issue(issues, "EPUB_VERSION_UNSUPPORTED", "warning", "epub", "EPUB package version is not 3.x",
                "package/@version is '" + ep.package_version + "'; EPUB accessibility metadata is defined for EPUB 3 packages.",
                "Upgrade the publication to EPUB 3 before relying on cross-audit results.");
    }
    // required metadata (mirrors DAISY Ace 1.4.6 / EPUB Accessibility 1.1 discovery metadata)
    std::vector<std::string> missing_req, missing_rec;
    if (ep.access_mode.empty()) missing_req.push_back("schema:accessMode");
    if (ep.accessibility_feature.empty()) missing_req.push_back("schema:accessibilityFeature");
    if (ep.accessibility_hazard.empty()) missing_req.push_back("schema:accessibilityHazard");
    if (ep.accessibility_summary.empty()) missing_rec.push_back("schema:accessibilitySummary");
    if (ep.access_mode_sufficient.empty()) missing_rec.push_back("schema:accessModeSufficient");
    if (!missing_req.empty()) {
      add_issue(issues, "META_REQUIRED_MISSING", "error", "epub", "Required EPUB accessibility metadata is missing",
                "Missing required package metadata: " + join(missing_req, ", ") + ". EPUB Accessibility 1.1 discoverability metadata and DAISY Ace require these properties.",
                "Add honest values for: " + join(missing_req, ", ") + ". Do not copy claims that the content does not support.", missing_req);
    }
    if (!missing_rec.empty()) {
      add_issue(issues, "META_RECOMMENDED_MISSING", "info", "epub", "Recommended EPUB accessibility metadata is missing",
                "Missing recommended package metadata: " + join(missing_rec, ", ") + ".", "Add honest values for: " + join(missing_rec, ", "), missing_rec);
    }

    // value validation
    std::vector<std::string> ev_invalid, ev_conflict, ev_typo;
    for (const auto& v : ep.access_mode)
      if (!access_mode_values().count(v)) ev_invalid.push_back("schema:accessMode = '" + v + "'");
    for (const auto& v : ep.accessibility_feature)
      if (!feature_values().count(v)) ev_invalid.push_back("schema:accessibilityFeature = '" + v + "'");
    for (const auto& v : ep.accessibility_hazard) {
      if (v == "unknownMotionSimultationHazard") {
        ev_typo.push_back("schema:accessibilityHazard = '" + v + "' (misspelled)");
      } else if (!hazard_values().count(v)) {
        ev_invalid.push_back("schema:accessibilityHazard = '" + v + "'");
      }
    }
    for (const auto& v : ep.accessibility_api)
      if (!api_values().count(v)) ev_invalid.push_back("schema:accessibilityAPI = '" + v + "'");
    for (const auto& v : ep.accessibility_control)
      if (!control_values().count(v)) ev_invalid.push_back("schema:accessibilityControl = '" + v + "'");
    for (const auto& v : ep.access_mode_sufficient) {
      auto toks = split_csv(v);
      bool bad = v.empty();
      for (auto t : toks) {
        t = trim(t);
        if (t != "auditory" && t != "tactile" && t != "textual" && t != "visual") bad = true;
      }
      if (bad) ev_invalid.push_back("schema:accessModeSufficient = '" + v + "'");
    }
    if (contains(ep.accessibility_feature, "none")) {
      for (const auto& v : ep.accessibility_feature)
        if (v != "none" && v != "unknown") {
          ev_conflict.push_back("schema:accessibilityFeature combines 'none' with '" + v + "'");
          break;
        }
    }
    if (contains(ep.accessibility_hazard, "none")) {
      for (const auto& v : ep.accessibility_hazard)
        if (v != "none" && v != "unknown") {
          ev_conflict.push_back("schema:accessibilityHazard combines 'none' with '" + v + "'");
          break;
        }
    }
    if (!ev_invalid.empty())
      add_issue(issues, "META_INVALID_VALUE", "warning", "epub", "EPUB accessibility metadata uses values outside the vocabulary",
                "One or more schema.org accessibility values are not in the W3C Accessibility Discoverability Vocabulary / Ace 1.4.6 allowed values.",
                "Replace each value with a valid vocabulary term.", ev_invalid);
    if (!ev_typo.empty())
      add_issue(issues, "META_HAZARD_TYPO", "warning", "epub", "Misspelled accessibility hazard value",
                "The correct W3C vocabulary term is 'unknownMotionSimulationHazard'.", "Correct the spelling.", ev_typo);
    if (!ev_conflict.empty())
      add_issue(issues, "META_DUPLICATE_CONFLICT", "warning", "epub", "Conflicting accessibility metadata values",
                "A 'none' value cannot be combined with specific feature or hazard values.", "Keep 'none' alone, or list the specific values only.", ev_conflict);
    if (!ep.accessibility_api.empty() || !ep.accessibility_control.empty()) {
      std::vector<std::string> ev;
      for (const auto& v : ep.accessibility_api) ev.push_back("schema:accessibilityAPI = " + v);
      for (const auto& v : ep.accessibility_control) ev.push_back("schema:accessibilityControl = " + v);
      add_issue(issues, "META_DISCOURAGED", "info", "epub", "Discouraged accessibility metadata properties present",
                "schema:accessibilityAPI and schema:accessibilityControl are discouraged by the current accessibility metadata guidance (DAISY Ace marks them discouraged).",
                "Prefer schema:accessibilityFeature values.", ev);
    }
    if (ep.has_certified_by && !ep.has_certifier_credential && !ep.has_certifier_report) {
      add_issue(issues, "META_CERTIFIER_INCOMPLETE", "info", "epub", "Certifier is not supported by a credential or report",
                "a11y:certifiedBy is present without a11y:certifierCredential or a11y:certifierReport.", "Add the certifier credential or report URL if available.");
    }
    std::vector<std::string> unrecognized;
    for (const auto& cf : ep.conforms)
      if (!cf.recognized) unrecognized.push_back("dcterms:conformsTo = '" + cf.raw + "'");
    if (unrecognized.empty() && ep.conforms_to_raw.empty()) {
      add_issue(issues, "META_CONFORMS_MISSING", "warning", "epub", "No dcterms:conformsTo accessibility conformance statement",
                "The package document does not state which accessibility specification / WCAG level the EPUB claims to conform to.",
                "Add dcterms:conformsTo with a recognised EPUB Accessibility 1.1 + WCAG profile when the publication has been assessed.");
    }
    if (!unrecognized.empty())
      add_issue(issues, "META_CONFORMS_UNRECOGNIZED", "warning", "epub", "Unrecognised dcterms:conformsTo statement",
                "The conformance string does not match the EPUB Accessibility 1.0/1.1 + WCAG 2.0/2.1/2.2 A/AA/AAA profiles or the legacy IDPF conformance URLs.",
                "Use a recognised conformance statement, e.g. 'EPUB Accessibility 1.1 - WCAG 2.2 Level AA'.", unrecognized);

    // content observations
    std::vector<std::string> cpw = ep.warnings;
    if (cpw.size() > 10) {
      std::vector<std::string> t(cpw.begin(), cpw.begin() + 10);
      t.push_back("... and " + std::to_string(cpw.size() - 10) + " more");
      cpw = t;
    }
    if (!cpw.empty())
      add_issue(issues, "EPUB_CONTENT_WARNING", "warning", "epub", "EPUB content could not be fully read",
                "Some package or content documents could not be read or parsed; findings that depend on their content are downgraded to 'not verified'.",
                "Fix the packaging or XML errors reported in the evidence.", cpw);
    const EpubObserved& o = ep.obs;
    if (o.images_missing_alt > 0) {
      add_issue(issues, "EPUB_CONTENT_IMG_NO_ALT", "warning", "epub", "Images without alternative text in spine content",
                std::to_string(o.images_missing_alt) + " of " + std::to_string(o.images_total) +
                    " <img> elements have no non-empty alt attribute and are not marked as decorative (role=presentation/none or aria-hidden=true).",
                "Add meaningful alt text, or mark purely decorative images with alt=\"\" and role=\"presentation\".");
    }
    if (!ep.has_nav_item && ep.package_version.size() && ep.package_version[0] == '3') {
      add_issue(issues, "EPUB_CONTENT_NAV_MISSING", "warning", "epub", "EPUB 3 navigation document not found",
                "No manifest item carries the 'nav' property.", "Add an XHTML navigation document with a toc nav element.");
    } else if (ep.has_nav_item && !o.toc) {
      add_issue(issues, "EPUB_CONTENT_NAV_TOC_MISSING", "warning", "epub", "Navigation document has no table of contents",
                "The nav document does not contain a <nav epub:type=\"toc\"> with links.", "Add a toc nav element.");
    }
    if (o.xhtml_parsed > 0 && o.docs_with_lang < o.xhtml_parsed) {
      add_issue(issues, "EPUB_CONTENT_LANG_MISSING", "info", "epub", "Not every content document declares a language",
                std::to_string(o.docs_with_lang) + " of " + std::to_string(o.xhtml_parsed) + " parsed content documents carry a lang/xml:lang attribute on <html>.",
                "Add xml:lang/lang to each content document to support language switching and TTS.");
    }
  }

  // ---- match + cross-audit ----
  int match_idx = -1;
  std::string match_status = "invalid", match_method, match_note;
  if (onix_ok && onix_xml.size() && ep.ok) {
    std::vector<std::string> candidates;
    for (size_t i = 0; i < onp.products.size(); ++i) {
      for (const auto& isbn : onp.products[i].isbns)
        if (contains(ep.isbns, isbn)) {
          candidates.push_back(std::to_string(i));
          break;
        }
    }
    auto better = [&](int a, int b) {
      // prefer a product that carries accessibility metadata, then a product with more feature codes
      const auto& pa = onp.products[a];
      const auto& pb = onp.products[b];
      bool aa = !pa.a11y_codes.empty() || pa.has_summary, ab = !pb.a11y_codes.empty() || pb.has_summary;
      if (aa != ab) return aa;
      return pa.feature_codes.size() > pb.feature_codes.size();
    };
    if (!candidates.empty()) {
      int best = (int)std::strtol(candidates[0].c_str(), nullptr, 10);
      for (size_t i = 1; i < candidates.size(); ++i) {
        int x = (int)std::strtol(candidates[i].c_str(), nullptr, 10);
        if (better(x, best)) best = x;
      }
      match_idx = best;
      match_status = "matched";
      match_method = "isbn13";
      if (candidates.size() > 1)
        add_issue(issues, "CROSS_MATCH_AMBIGUOUS", "info", "cross", "Several ONIX products share the EPUB ISBN",
                  std::to_string(candidates.size()) + " products match the EPUB identifiers; the product with accessibility metadata and the most feature claims was selected.",
                  "Keep one ONIX product per EPUB ISBN/format to avoid ambiguity.");
    } else {
      std::string nt = norm_title(ep.title);
      if (nt.size() >= 4) {
        for (size_t i = 0; i < onp.products.size(); ++i) {
          if (norm_title(onp.products[i].title) == nt) {
            if (match_idx < 0 || better((int)i, match_idx)) match_idx = (int)i;
          }
        }
      }
      if (match_idx >= 0) {
        match_status = "matched";
        match_method = "title";
        match_note = "No shared ISBN; matched on normalised title.";
        add_issue(issues, "CROSS_MATCHED_BY_TITLE", "info", "cross", "ONIX product matched to EPUB by title only",
                  "No ISBN-10/ISBN-13 is shared between the ONIX product and the EPUB package document; matched on normalised title '" + ep.title + "'.",
                  "Add the same ISBN (ONIX ProductIDType 15 / EPUB identifier-type onix:codelist5 15) to both records.");
      } else {
        match_status = "no_match";
        std::vector<std::string> oi;
        for (const auto& p : onp.products) oi.insert(oi.end(), p.isbns.begin(), p.isbns.end());
        add_issue(issues, "CROSS_NO_ISBN_MATCH", "error", "cross", "ONIX message and EPUB do not describe the same product",
                  "No ONIX product shares an ISBN-13 with the EPUB identifiers and no title matches. ONIX ISBNs: [" + join(oi, ", ") + "]; EPUB ISBNs: [" +
                      join(ep.isbns, ", ") + "]; EPUB title: '" + ep.title + "'; ONIX titles: [" +
                      [&]() {
                        std::vector<std::string> t;
                        for (const auto& p : onp.products) t.push_back(p.title);
                        return join(t, " | ");
                      }() + "].",
                  "Pair the correct ONIX message and EPUB, or align their ISBN identifiers.");
      }
    }
  }

  const OnixProduct* prod = nullptr;
  if (match_idx >= 0 && onix_ok) prod = &onp.products[match_idx];

  // Structure for hazards / conformance / repairs
  std::string hazard_status = "not_evaluated", hazard_sev = "info", hazard_detail, hazard_onix_state, hazard_epub_state;
  std::vector<std::string> hazard_mismatches;
  std::string conf_status = "not_evaluated", conf_sev = "info", conf_detail;
  struct ConfProfile {
    std::string spec, wcag, level;
    bool recognized = false;
  };
  ConfProfile onix_conf, epub_conf, best_epub_conf;
  bool onix_conf_claims = false, epub_conf_declared = false;
  std::vector<std::string> onix_conf_codes;
  std::vector<std::string> underclaim_codes, overclaim_codes;

  if (prod) {
    const OnixProduct& p = *prod;
    const bool content_complete = ep.obs.xhtml_docs > 0 && ep.obs.xhtml_parsed == ep.obs.xhtml_docs;

    // ---------- feature matrix ----------
    for (const auto& def : row_defs()) {
      RowResult r;
      r.def = def;
      r.onix_claims = false;
      for (const auto& c : def.onix)
        if (contains(p.a11y_codes, c)) r.onix_claims = true;
      r.epub_declares = false;
      for (const auto& v : def.epub) {
        for (const auto& d : ep.accessibility_feature) {
          if (d == v || starts_with(d, v + "/")) r.epub_declares = true;
        }
      }
      Obs obs = Obs::Unknown;
      if (def.obs_kind[0] != '\0') {
        obs = observe_kind(def.obs_kind, ep, content_complete);
        // languageTagging / landmarks have no EPUB accessibilityFeature vocabulary term; declared-only on the EPUB side
        r.observed = obs;
      }
      std::string det;
      if (def.obs_kind[0] != '\0') det = obs_detail(def.obs_kind, ep, obs);
      else det = "declaration-only: no reliable package-level observation";
      // classification
      bool decl_only = (obs == Obs::Unknown || obs == Obs::Na);
      if (decl_only) {
        if (r.onix_claims && r.epub_declares) {
          r.status = "agree_declared";
          r.severity = "pass";
        } else if (r.onix_claims && !r.epub_declares) {
          r.status = "onix_unverified";
          r.severity = "info";
        } else if (!r.onix_claims && r.epub_declares) {
          r.status = "onix_underclaim";
          r.severity = "warning";
        } else {
          r.status = "neither";
          r.severity = "pass";
        }
        if (obs == Obs::Na && r.onix_claims) det += " (no content of this kind in the EPUB; claim not verifiable)";
      } else if (obs == Obs::Yes) {
        if (r.onix_claims && r.epub_declares) {
          r.status = "agree";
          r.severity = "pass";
        } else if (r.onix_claims) {
          // Rows without an EPUB vocabulary term (languageTagging, landmarkNavigation) are verified by content alone.
          if (r.def.epub.empty()) {
            r.status = "agree_content";
            r.severity = "pass";
          } else {
            r.status = "epub_undeclares";
            r.severity = "warning";
          }
        } else if (r.epub_declares) {
          r.status = "onix_underclaim";
          r.severity = "warning";
        } else if (r.def.epub.empty()) {
          r.status = "neither";
          r.severity = "pass";
        } else {
          r.status = "undeclared_both";
          r.severity = "info";
        }
      } else if (obs == Obs::No) {
        if (r.onix_claims && r.epub_declares) {
          r.status = "both_overclaim";
          r.severity = "error";
        } else if (r.onix_claims) {
          r.status = "onix_overclaim";
          r.severity = "error";
        } else if (r.epub_declares) {
          r.status = "epub_overclaim";
          r.severity = "warning";
        } else {
          r.status = "neither";
          r.severity = "pass";
        }
      } else {  // Partial
        if (r.onix_claims) {
          r.status = "onix_overclaim_partial";
          r.severity = "warning";
        } else if (r.epub_declares) {
          r.status = "onix_underclaim";
          r.severity = "warning";
        } else {
          r.status = "undeclared_both";
          r.severity = "info";
        }
      }
      r.detail = det;
      rows.push_back(r);
    }

    // per-row issues
    std::vector<std::string> unverified_claims;
    for (const auto& r : rows) {
      std::string title = r.def.label;
      if (r.status == "onix_overclaim" || r.status == "both_overclaim") {
        std::string codes = join(r.def.onix, ", ");
        add_issue(issues, "CROSS_CLAIM_UNSUPPORTED", "error", "cross", "ONIX claims a feature the EPUB content does not support: " + title,
                  "ONIX List 196 code(s) " + codes + " (" + title + ") are claimed, but the EPUB content contradicts the claim. " + r.detail +
                      (r.epub_declares ? " The EPUB package metadata makes the same unsupported declaration." : ""),
                  "Remove the unsupported ONIX code(s) " + codes + " or fix the EPUB content so the claim becomes true; then re-run the audit.",
                  {"ONIX: ProductFormFeatureType 09 value(s) " + codes, "EPUB: " + r.detail});
        for (auto c : r.def.onix) overclaim_codes.push_back(c);
      } else if (r.status == "onix_overclaim_partial") {
        add_issue(issues, "CROSS_CLAIM_PARTIAL", "warning", "cross", "ONIX feature claim is only partially supported: " + title,
                  "ONIX List 196 code(s) " + join(r.def.onix, ", ") + " (" + title + ") are claimed, but the EPUB only partially supports the claim. " + r.detail,
                  "Make the claim true across the whole publication or downgrade the ONIX claim.", {"EPUB: " + r.detail});
      } else if (r.status == "epub_undeclares") {
        add_issue(issues, "CROSS_FEATURE_UNDECLARED_IN_EPUB", "warning", "cross", "ONIX claim is supported by content but missing from EPUB metadata: " + title,
                  "ONIX claims List 196 code(s) " + join(r.def.onix, ", ") + " and the EPUB content supports the claim, but the EPUB package metadata does not declare the matching schema:accessibilityFeature value. " + r.detail,
                  "Add the matching schema:accessibilityFeature value to the OPF package document (or remove the ONIX code).", {"EPUB: " + r.detail});
      } else if (r.status == "onix_underclaim") {
        add_issue(issues, "CROSS_FEATURE_UNDECLARED", "warning", "cross", "EPUB feature not reflected in ONIX: " + title,
                  "The EPUB declares " + (r.def.epub.empty() ? std::string("this feature") : join(r.def.epub, " / ")) + " but the ONIX product has no matching List 196 code (" + join(r.def.onix, ", ") + "). " + r.detail,
                  "Add the matching List 196 code to the ONIX product or remove the unsupported EPUB declaration.",
                  {"EPUB: " + r.detail + "; dcterms/feature declaration present"});
        for (auto c : r.def.onix) underclaim_codes.push_back(c);
      } else if (r.status == "epub_overclaim") {
        add_issue(issues, "CROSS_EPUB_CLAIM_UNSUPPORTED", "warning", "cross", "EPUB metadata declares a feature the content does not support: " + title,
                  "schema:accessibilityFeature declares " + join(r.def.epub, " / ") + " but the observed content contradicts it. " + r.detail,
                  "Fix the content or remove the unsupported schema:accessibilityFeature value.", {"EPUB: " + r.detail});
      } else if (r.status == "undeclared_both") {
        add_issue(issues, "CROSS_FEATURE_UNDECLARED_BOTH", "info", "cross", "Feature exists in content but neither file declares it: " + title,
                  "Observed content supports this feature, but neither ONIX (List 196 " + join(r.def.onix, ", ") + ") nor the EPUB package metadata declares it. " + r.detail,
                  "Declare the feature in both files if it is genuine and complete.", {"EPUB: " + r.detail});
      } else if (r.status == "onix_unverified") {
        unverified_claims.push_back(join(r.def.onix, "/") + " " + title + " (" + r.detail + ")");
      }
    }
    if (!unverified_claims.empty()) {
      add_issue(issues, "CROSS_CLAIM_UNVERIFIED", "info", "cross", "ONIX claims that cannot be verified from the EPUB package",
                "These ONIX claims describe properties that this audit does not attempt to observe in content (declaration-only or no relevant content). They are not counted as errors.",
                "Verify these claims manually or with DAISY Ace / manual testing.", unverified_claims);
    }

    // ---------- conformance ----------
    onix_conf_claims = false;
    for (const auto& c : p.conformance) {
      if (c == "02" || c == "03" || c == "04" || c == "80" || c == "81" || c == "82" || c == "84" || c == "85" || c == "86")
        onix_conf_claims = true;
    }
    if (contains(p.conformance, "04")) onix_conf.spec = "1.1";
    else if (contains(p.conformance, "02") || contains(p.conformance, "03")) onix_conf.spec = "1.0";
    if (contains(p.wcag_versions, "82")) onix_conf.wcag = "2.2";
    else if (contains(p.wcag_versions, "81")) onix_conf.wcag = "2.1";
    else if (contains(p.wcag_versions, "80")) onix_conf.wcag = "2.0";
    if (contains(p.wcag_levels, "86")) onix_conf.level = "AAA";
    else if (contains(p.wcag_levels, "85")) onix_conf.level = "AA";
    else if (contains(p.wcag_levels, "84")) onix_conf.level = "A";
    else if (contains(p.conformance, "03")) onix_conf.level = "AA";
    else if (contains(p.conformance, "02")) onix_conf.level = "A";
    onix_conf.recognized = onix_conf_claims;
    for (const auto& c : p.conformance)
      if (c == "01" || c == "02" || c == "03" || c == "04" || c == "80" || c == "81" || c == "82" || c == "84" || c == "85" || c == "86")
        onix_conf_codes.push_back(c);
    best_epub_conf = ConfProfile();
    for (const auto& cf : ep.conforms) {
      if (!cf.recognized) continue;
      epub_conf_declared = true;
      int lv = cf.level == "AAA" ? 3 : cf.level == "AA" ? 2 : 1;
      int bl = best_epub_conf.level == "AAA" ? 3 : best_epub_conf.level == "AA" ? 2 : best_epub_conf.level == "A" ? 1 : 0;
      bool take = bl == 0 || lv > bl || (lv == bl && cf.wcag > best_epub_conf.wcag) || (lv == bl && cf.wcag == best_epub_conf.wcag && cf.spec > best_epub_conf.spec);
      if (take) {
        best_epub_conf.spec = cf.spec;
        best_epub_conf.wcag = cf.wcag;
        best_epub_conf.level = cf.level;
        best_epub_conf.recognized = true;
      }
    }
    epub_conf = best_epub_conf;
    int on_level = onix_conf.level == "AAA" ? 3 : onix_conf.level == "AA" ? 2 : onix_conf.level == "A" ? 1 : 0;
    int ep_level = epub_conf.level == "AAA" ? 3 : epub_conf.level == "AA" ? 2 : epub_conf.level == "A" ? 1 : 0;
    std::string onix_summary = "spec=" + or_none(onix_conf.spec) + ", WCAG=" + or_none(onix_conf.wcag) + ", level=" + or_none(onix_conf.level);
    std::string epub_summary = "spec=" + or_none(epub_conf.spec) + ", WCAG=" + or_none(epub_conf.wcag) + ", level=" + or_none(epub_conf.level);
    if (!onix_conf_claims && !epub_conf_declared) {
      conf_status = "undeclared";
      conf_sev = "info";
      conf_detail = "Neither ONIX nor the EPUB declares an EPUB accessibility conformance profile.";
      add_issue(issues, "CROSS_CONFORMANCE_UNDECLARED", "info", "cross", "No accessibility conformance profile declared in either file",
                "ONIX has no List 196 conformance codes (02-04, 80-86) and the EPUB has no recognised dcterms:conformsTo statement.",
                "After a real assessment, declare the conformance profile in both files.");
    } else if (onix_conf_claims && !epub_conf_declared) {
      conf_status = "overclaim";
      conf_sev = "error";
      conf_detail = "ONIX claims " + onix_summary + " but the EPUB has no recognised dcterms:conformsTo profile.";
      add_issue(issues, "CROSS_CONFORMANCE_OVERCLAIM", "error", "cross", "ONIX claims accessibility conformance that the EPUB does not declare",
                "ONIX claims " + onix_summary + " (List 196 codes " + join(onix_conf_codes, ", ") + "), but the EPUB package document has " +
                    (ep.conforms_to_raw.empty() ? std::string("no dcterms:conformsTo statement") : std::string("only unrecognised dcterms:conformsTo value(s): ") + join(ep.conforms_to_raw, " | ")) + ".",
                "Either add a matching, honest dcterms:conformsTo statement to the EPUB, or remove the ONIX conformance claim.",
                {"ONIX: " + onix_summary + " (codes " + join(onix_conf_codes, ", ") + ")", "EPUB: conformsTo=[" + join(ep.conforms_to_raw, " | ") + "]"});
      for (auto c : onix_conf_codes) {
        if (c == "02" || c == "03" || c == "04" || c == "80" || c == "81" || c == "82" || c == "84" || c == "85" || c == "86") overclaim_codes.push_back(c);
      }
    } else if (!onix_conf_claims && epub_conf_declared) {
      conf_status = "missing_onix";
      conf_sev = "warning";
      conf_detail = "EPUB claims " + epub_summary + " but ONIX has no conformance codes.";
      add_issue(issues, "CROSS_CONFORMANCE_MISSING_ONIX", "warning", "cross", "EPUB conformance profile is missing from ONIX",
                "The EPUB declares " + epub_summary + " via dcterms:conformsTo, but the ONIX product has no List 196 conformance codes (02-04, 80-86).",
                "Add the matching ONIX conformance codes (e.g. 04 + WCAG version + level) to the product.", {"EPUB: " + epub_summary});
    } else {
      // both declared: compare
      bool err = false;
      std::vector<std::string> evs;
      if (onix_conf.spec == "1.1" && epub_conf.spec == "1.0") {
        err = true;
        evs.push_back("ONIX claims EPUB Accessibility 1.1 (04) but EPUB dcterms:conformsTo declares EPUB Accessibility 1.0");
      }
      if (on_level > 0 && on_level > ep_level) {
        err = true;
        evs.push_back("ONIX claims WCAG level " + onix_conf.level + " but EPUB declares level " + epub_conf.level);
      } else if (on_level > 0 && on_level < ep_level) {
        evs.push_back("UNDERCLAIM: ONIX claims WCAG level " + onix_conf.level + " but EPUB declares level " + epub_conf.level);
      }
      if (!onix_conf.wcag.empty() && onix_conf.wcag != epub_conf.wcag) {
        if (onix_conf.wcag > epub_conf.wcag) {
          err = true;
          evs.push_back("ONIX claims WCAG " + onix_conf.wcag + " but EPUB declares WCAG " + epub_conf.wcag);
        } else {
          evs.push_back("UNDERCLAIM: ONIX claims WCAG " + onix_conf.wcag + " but EPUB declares WCAG " + epub_conf.wcag);
        }
      }
      bool under = false;
      for (const auto& s : evs)
        if (starts_with(s, "UNDERCLAIM")) under = true;
      if (err) {
        conf_status = "overclaim";
        conf_sev = "error";
        conf_detail = "ONIX claims " + onix_summary + " but the EPUB declares " + epub_summary + ".";
        add_issue(issues, "CROSS_CONFORMANCE_OVERCLAIM", "error", "cross", "ONIX conformance profile overstates the EPUB declaration",
                  "ONIX claims " + onix_summary + " (codes " + join(onix_conf_codes, ", ") + ") while the EPUB declares " + epub_summary + ".",
                  "Align ONIX conformance codes with the EPUB's assessed conformance profile, or update the EPUB assessment.",
                  [&]() { std::vector<std::string> ev = {"ONIX: " + onix_summary, "EPUB: " + epub_summary}; ev.insert(ev.end(), evs.begin(), evs.end()); return ev; }());
        for (auto c : onix_conf_codes)
          if (c == "02" || c == "03" || c == "04" || c == "80" || c == "81" || c == "82" || c == "84" || c == "85" || c == "86") overclaim_codes.push_back(c);
      } else if (under) {
        conf_status = "underclaim";
        conf_sev = "warning";
        conf_detail = "ONIX claims " + onix_summary + " while the EPUB declares " + epub_summary + ".";
        add_issue(issues, "CROSS_CONFORMANCE_UNDERCLAIM", "warning", "cross", "ONIX conformance profile understates the EPUB declaration",
                  "ONIX claims " + onix_summary + " while the EPUB declares the stronger profile " + epub_summary + ".",
                  "Raise the ONIX conformance codes to match the EPUB assessment, or verify which record is stale.",
                  [&]() { std::vector<std::string> ev = {"ONIX: " + onix_summary, "EPUB: " + epub_summary}; ev.insert(ev.end(), evs.begin(), evs.end()); return ev; }());
      } else {
        conf_status = "agree";
        conf_sev = "pass";
        conf_detail = "ONIX " + onix_summary + " is consistent with EPUB " + epub_summary + ".";
      }
    }
    if (contains(p.a11y_codes, "09") && epub_conf_declared) {
      add_issue(issues, "CROSS_INACCESSIBLE_CONFLICT", "warning", "cross", "ONIX describes the product as inaccessible while the EPUB declares conformance",
                "ONIX List 196 code 09 ('Inaccessible, or known limited accessibility') is combined with an EPUB dcterms:conformsTo statement (" + epub_summary + ").",
                "Verify which statement is current; code 09 should not be combined with a conformance claim.");
    }

    // ---------- hazards ----------
    hazard_onix_state = hazard_state_onix(p.hazards);
    auto epub_haz = ep.accessibility_hazard;
    // Normalise the known Ace vocabulary typo for comparison purposes.
    for (auto& h : epub_haz)
      if (h == "unknownMotionSimultationHazard") h = "unknownMotionSimulationHazard";
    hazard_epub_state = hazard_state_epub(epub_haz);
    bool onix_has_h = !p.hazards.empty();
    bool epub_has_h = !epub_haz.empty();
    const char* hnames[3] = {"flashing", "sound", "motionSimulation"};
    if (!onix_has_h && !epub_has_h) {
      hazard_status = "missing_both";
      hazard_sev = "warning";
      hazard_detail = "Neither ONIX (type 12) nor the EPUB (schema:accessibilityHazard) declares hazard metadata.";
      add_issue(issues, "CROSS_HAZARD_MISSING_ONIX", "warning", "cross", "No ONIX hazard metadata (ProductFormFeatureType 12 / List 143)",
                "Neither file declares accessibility hazards; a hazard statement (at least code 00 when none are known) is expected for EAA disclosure.",
                "After assessment, add List 143 hazard codes (type 12) to ONIX and matching schema:accessibilityHazard values to the EPUB.");
    } else if (onix_has_h && !epub_has_h) {
      hazard_status = "missing_epub";
      hazard_sev = "warning";
      hazard_detail = "ONIX declares hazards " + join(p.hazards, ",") + " but the EPUB has no schema:accessibilityHazard.";
      add_issue(issues, "CROSS_HAZARD_MISSING_EPUB", "warning", "cross", "ONIX hazard metadata is missing from the EPUB",
                "ONIX declares List 143 code(s) " + join(p.hazards, ", ") + " (" + hazard_onix_state + ") but the EPUB package document has no schema:accessibilityHazard metadata.",
                "Add honest schema:accessibilityHazard values to the OPF matching the ONIX hazard assessment.");
    } else if (!onix_has_h && epub_has_h) {
      hazard_status = "missing_onix";
      hazard_sev = "warning";
      hazard_detail = "EPUB declares hazards [" + join(epub_haz, ", ") + "] but ONIX has no type 12 hazard metadata.";
      add_issue(issues, "CROSS_HAZARD_MISSING_ONIX", "warning", "cross", "EPUB hazard metadata is missing from ONIX",
                "The EPUB declares schema:accessibilityHazard [" + join(epub_haz, ", ") + ", " + hazard_epub_state + "] but the ONIX product has no ProductFormFeatureType 12 hazard metadata.",
                "Add the matching List 143 codes (type 12) to the ONIX product.");
    } else {
      // both declare: compare per type
      auto os = split_csv(hazard_onix_state);
      auto es_csv = split_csv(hazard_epub_state);
      bool hard = false, soft = false;
      for (int t = 0; t < 3; ++t) {
        const std::string& a = os[t];
        const std::string& b = es_csv[t];
        if (a == "unstated" || b == "unstated") continue;
        if (a == b) continue;
        if ((a == "present" && b == "absent") || (a == "absent" && b == "present")) {
          hard = true;
          hazard_mismatches.push_back(std::string(hnames[t]) + ": ONIX=" + a + " vs EPUB=" + b + " (contradiction)");
        } else {
          soft = true;
          hazard_mismatches.push_back(std::string(hnames[t]) + ": ONIX=" + a + " vs EPUB=" + b + " (different certainty)");
        }
      }
      if (hard) {
        hazard_status = "mismatch";
        hazard_sev = "error";
        hazard_detail = "ONIX hazard codes (" + join(p.hazards, ",") + ") contradict EPUB schema:accessibilityHazard (" + join(epub_haz, ", ") + ").";
        add_issue(issues, "CROSS_HAZARD_MISMATCH", "error", "cross", "ONIX and EPUB hazard declarations contradict each other",
                  "Hazard state derived from ONIX List 143 [" + hazard_onix_state + "] contradicts the EPUB declaration [" + hazard_epub_state + "].",
                  "Re-assess hazards and align ONIX type 12 codes with the EPUB schema:accessibilityHazard values.", hazard_mismatches);
      } else if (soft) {
        hazard_status = "inconsistent";
        hazard_sev = "warning";
        hazard_detail = "ONIX hazards (" + join(p.hazards, ",") + ") and EPUB hazards (" + join(epub_haz, ", ") + ") differ in certainty.";
        add_issue(issues, "CROSS_HAZARD_INCONSISTENT", "warning", "cross", "ONIX and EPUB hazard declarations differ in certainty",
                  "Hazard state derived from ONIX List 143 [" + hazard_onix_state + "] differs from the EPUB declaration [" + hazard_epub_state + "].",
                  "Use the same hazard assessment in both records.", hazard_mismatches);
      } else {
        hazard_status = "agree";
        hazard_sev = "pass";
        hazard_detail = "ONIX hazards (" + join(p.hazards, ",") + ") are consistent with EPUB schema:accessibilityHazard (" + join(epub_haz, ", ") + ").";
      }
    }

    // ---------- summary metadata ----------
    bool epub_sum = !ep.accessibility_summary.empty() && !ep.accessibility_summary[0].empty();
    bool onix_sum = p.has_summary && !p.summary.empty();
    if (epub_sum && !onix_sum) {
      add_issue(issues, "CROSS_SUMMARY_MISSING_ONIX", "warning", "cross", "EPUB accessibility summary is missing from ONIX",
                "The EPUB has schema:accessibilitySummary but the ONIX product has no List 196 code 00 ProductFormFeatureDescription.",
                "Add List 196 code 00 with a summary consistent with the EPUB.");
    } else if (!epub_sum && onix_sum) {
      add_issue(issues, "CROSS_SUMMARY_MISSING_EPUB", "warning", "cross", "ONIX accessibility summary is missing from the EPUB",
                "ONIX carries an accessibility summary (code 00) but the EPUB package document has no schema:accessibilitySummary.",
                "Add the same summary as schema:accessibilitySummary in the OPF.");
    }

  }

  // Repairs need to be emitted inside the report; rebuild them in a dedicated block would duplicate logic.
  // Instead we emit a second pass with the same deterministic rules through a small helper struct kept above.
  // (See repairs_emission below.)
  // For simplicity and single-pass determinism, we recompute the list here from the same inputs.
  struct RepairOut {
    std::string id, target, title, rationale, snippet, safety;
  };
  std::vector<RepairOut> repairs_out;
  if (prod && ep.ok) {
    const OnixProduct& p = *prod;
    for (const auto& r : rows) {
      if (r.def.onix.empty()) continue;
      if (r.status == "onix_underclaim" && r.observed == Obs::Yes) {
        repairs_out.push_back({"ONIX_ADD_FEATURE_" + r.def.onix[0], "ONIX", "Declare " + std::string(r.def.label) + " in ONIX (List 196 code " + r.def.onix[0] + ")",
                               "Observed in EPUB content and declared in EPUB metadata (" + r.detail + "), but missing from the ONIX product. Insert inside <DescriptiveDetail> of Product '" + p.record_reference + "'.",
                               pff_snippet("09", r.def.onix[0], onp.format == "short"), "verified_observed"});
      }
    }
    for (const auto& r : rows) {
      if (r.status == "epub_undeclares" && !r.def.epub.empty()) {
        repairs_out.push_back({"OPF_ADD_FEATURE_" + std::string(r.def.key), "OPF", "Declare " + r.def.epub[0] + " in the OPF",
                               "ONIX claims List 196 code(s) " + join(r.def.onix, ", ") + " and the EPUB content supports the claim (" + r.detail + "). Insert inside <metadata> of the package document.",
                               "<meta property=\"schema:accessibilityFeature\">" + r.def.epub[0] + "</meta>", "verified_observed"});
      }
    }
    auto norm_epub_haz = ep.accessibility_hazard;
    for (auto& h : norm_epub_haz)
      if (h == "unknownMotionSimultationHazard") h = "unknownMotionSimulationHazard";
    if (hazard_status == "missing_onix" && epub_hazards_all_absent(norm_epub_haz)) {
      repairs_out.push_back({"ONIX_ADD_HAZARD_00", "ONIX", "Declare 'No known hazards or warnings' in ONIX (List 143 code 00)",
                             "The EPUB declares only no-hazard values [" + join(norm_epub_haz, ", ") + "]; add type 12 / value 00 inside <DescriptiveDetail> of Product '" + p.record_reference + "'.",
                             pff_snippet("12", "00", onp.format == "short"), "align_to_other_file"});
    }
    {
      bool onix_says_none = contains(p.hazards, "00");
      if (!onix_says_none && !p.hazards.empty()) {
        onix_says_none = true;
        for (const auto& h : p.hazards)
          if (h != "14" && h != "16" && h != "18") onix_says_none = false;
      }
      if (hazard_status == "missing_epub" && onix_says_none) {
        repairs_out.push_back({"OPF_ADD_HAZARD_NONE", "OPF", "Declare schema:accessibilityHazard 'none' in the OPF",
                               "ONIX declares no accessibility hazards (" + join(p.hazards, ", ") + "), so the EPUB package document should state the same. Review before applying.",
                               "<meta property=\"schema:accessibilityHazard\">none</meta>", "align_to_other_file"});
      }
    }
    {
      std::vector<std::string> rm;
      auto add_unique = [&](const std::string& c) {
        if (std::find(rm.begin(), rm.end(), c) == rm.end()) rm.push_back(c);
      };
      for (auto c : overclaim_codes) add_unique(c);
      std::sort(rm.begin(), rm.end());
      if (!rm.empty()) {
        std::string body = "<!-- BookA11y Bridge: review/remove the following ProductFormFeature blocks in Product \"" + p.record_reference +
                           "\" because the EPUB does not support the claim. -->\n";
        for (auto c : rm) {
          bool conf_code = c == "02" || c == "03" || c == "04" || c == "80" || c == "81" || c == "82" || c == "84" || c == "85" || c == "86";
          if (onp.format == "short")
            body += "<!-- remove: <productformfeature><b334>09</b334><b335>" + c + "</b335></productformfeature> -->";
          else
            body += "<!-- remove: <ProductFormFeature><ProductFormFeatureType>09</ProductFormFeatureType><ProductFormFeatureValue>" + c +
                    "</ProductFormFeatureValue></ProductFormFeature> -->";
          body += " <!-- " + std::string(conf_code ? "conformance code" : list196_label(c)) + " -->\n";
        }
        repairs_out.push_back({"ONIX_REMOVE_UNSUPPORTED", "ONIX", "Remove or correct unsupported ONIX accessibility claims",
                               "Codes " + join(rm, ", ") + " are claimed in ONIX but contradicted by the EPUB content or its conformance declaration. Commented blocks are a review checklist, not a patch to publish unedited.",
                               body, "manual_review"});
      }
    }
    {
      std::vector<std::string> bad;
      for (const auto& c : p.a11y_codes)
        if (!is_valid_list196(c)) bad.push_back(c);
      if (!bad.empty()) {
        std::string body = "<!-- BookA11y Bridge: these ProductFormFeatureValue codes under type 09 are not valid List 196 codes. -->\n";
        for (auto c : bad)
          if (onp.format == "short")
            body += "<!-- remove or correct: <productformfeature><b334>09</b334><b335>" + c + "</b335></productformfeature> -->\n";
          else
            body += "<!-- remove or correct: <ProductFormFeature><ProductFormFeatureType>09</ProductFormFeatureType><ProductFormFeatureValue>" + c +
                    "</ProductFormFeatureValue></ProductFormFeature> -->\n";
        repairs_out.push_back({"ONIX_REMOVE_UNKNOWN_CODE", "ONIX", "Remove or correct unknown List 196 code(s)",
                               "Unknown List 196 value(s) in Product '" + p.record_reference + "': " + join(bad, ", ") + ".", body, "manual_review"});
      }
    }
  }

  // ---- summary ----
  int errors = 0, warnings = 0, infos = 0;
  for (const auto& i : issues) {
    if (i.severity == "error") errors++;
    else if (i.severity == "warning") warnings++;
    else infos++;
  }
  int passes = 0, claims_checked = 0, claims_supported = 0, claims_unsupported = 0, claims_unverifiable = 0;
  for (const auto& r : rows) {
    if (r.severity == "pass") passes++;
    bool observable = !(r.observed == Obs::Unknown || r.observed == Obs::Na);
    if (observable) claims_checked++;
    if (r.onix_claims) {
      if (observable && (r.observed == Obs::Yes || r.observed == Obs::Partial)) claims_supported++;
      else if (observable && r.observed == Obs::No) claims_unsupported++;
      else claims_unverifiable++;
    }
  }
  int score = 100 - 8 * errors - 3 * warnings;
  if (score < 0) score = 0;
  std::string verdict = errors > 0 ? "BLOCK" : (warnings > 0 ? "REVIEW" : "CLEAR");

  // ================================================================ emit JSON
  w.raw("{");
  w.kv("schema", "booka11y-bridge/audit/1.0");
  w.raw(",");
  w.key("engine");
  w.raw("{\"name\":\"booka11y-engine\",\"version\":");
  w.s(engine_version());
  w.raw(",\"ruleset\":\"2026-12-22\"}");

  // ---- onix ----
  w.raw(",");
  w.key("onix");
  w.raw("{");
  w.kb("parsed", onix_ok);
  w.raw(",");
  w.kv("release", onp.release);
  w.raw(",");
  w.kv("format", onp.format);
  w.raw(",");
  w.kv("namespace", onp.ns);
  w.raw(",");
  w.key("parse_error");
  if (!onix_ok) {
    w.raw("{\"message\":");
    w.s(onp.error);
    w.raw(",\"line\":");
    w.n(onp.line);
    w.raw(",\"column\":");
    w.n(onp.col);
    w.raw("}");
  } else {
    w.raw("null");
  }
  w.raw(",");
  w.key("xsd");
  {
    const XsdResult* xr = nullptr;
    if (xsd)
      for (const auto& it : xsd->items)
        if (it.index == 0) xr = &it;
    if (xr) {
      w.raw("{");
      w.kv("status", xr->status);
      w.raw(",");
      w.kv("schema", xr->schema);
      w.raw(",");
      w.kv("engine", xr->engine);
      w.raw(",");
      w.key("errors");
      w.raw("[");
      for (size_t i = 0; i < xr->errors.size(); ++i) {
        if (i) w.raw(",");
        w.raw("{");
        w.kn("line", xr->errors[i].line);
        w.raw(",");
        w.kv("code", xr->errors[i].code);
        w.raw(",");
        w.kv("message", xr->errors[i].message);
        w.raw("}");
      }
      w.raw("],");
      w.kn("error_count", (long long)xr->errors.size());
      w.raw("}");
    } else {
      w.raw("{\"status\":\"not_run\",\"schema\":\"\",\"engine\":\"\",\"errors\":[],\"error_count\":0}");
    }
  }
  w.raw(",");
  w.kn("product_count", (long long)onp.products.size());
  w.raw(",");
  w.key("products");
  w.raw("[");
  for (size_t pi = 0; pi < onp.products.size(); ++pi) {
    const OnixProduct& p = onp.products[pi];
    if (pi) w.raw(",");
    w.raw("{");
    w.kv("record_reference", p.record_reference);
    w.raw(",");
    w.kv("title", p.title);
    w.raw(",");
    w.kv("product_form", p.product_form);
    w.raw(",");
    w.kv("format_version", p.format_version_code);
    w.raw(",");
    w.ka("isbns", p.isbns);
    w.raw(",");
    w.ka("isbns_raw", p.isbns_raw);
    w.raw(",");
    w.ka("a11y_codes", p.a11y_codes);
    w.raw(",");
    w.ka("feature_codes", p.feature_codes);
    w.raw(",");
    w.ka("hazards", p.hazards);
    w.raw(",");
    w.ka("conformance", p.conformance);
    w.raw(",");
    w.ka("wcag_versions", p.wcag_versions);
    w.raw(",");
    w.ka("wcag_levels", p.wcag_levels);
    w.raw(",");
    w.ka("exemptions", p.exemptions);
    w.raw(",");
    w.kv("summary", p.summary);
    w.raw(",");
    w.kv("certifier", p.certifier);
    w.raw(",");
    w.kv("credential", p.credential);
    w.raw(",");
    w.kv("certifier_report", p.certifier_report);
    w.raw(",");
    w.kv("assessment_date", p.assessment_date);
    w.raw("}");
  }
  w.raw("]");
  w.raw("}");

  // ---- epub ----
  w.raw(",");
  w.key("epub");
  w.raw("{");
  w.kb("zip_ok", ep.zip_ok);
  w.raw(",");
  w.kb("parsed", ep.ok);
  w.raw(",");
  w.kv("error", ep.ok ? "" : ep.error);
  w.raw(",");
  w.kv("package_version", ep.package_version);
  w.raw(",");
  w.kv("opf_path", ep.opf_path);
  w.raw(",");
  w.kv("unique_identifier", ep.unique_identifier);
  w.raw(",");
  w.kv("title", ep.title);
  w.raw(",");
  w.kv("modified", ep.modified);
  w.raw(",");
  w.ka("identifiers", ep.identifiers);
  w.raw(",");
  w.ka("isbns", ep.isbns);
  w.raw(",");
  w.ka("isbns_raw", ep.isbns_raw);
  w.raw(",");
  w.ka("languages", ep.languages);
  w.raw(",");
  w.ka("creators", ep.creators);
  w.raw(",");
  w.key("a11y");
  w.raw("{");
  w.ka("accessMode", ep.access_mode);
  w.raw(",");
  w.ka("accessModeSufficient", ep.access_mode_sufficient);
  w.raw(",");
  w.ka("accessibilityFeature", ep.accessibility_feature);
  w.raw(",");
  w.ka("accessibilityHazard", ep.accessibility_hazard);
  w.raw(",");
  w.ka("accessibilitySummary", ep.accessibility_summary);
  w.raw(",");
  w.ka("accessibilityAPI", ep.accessibility_api);
  w.raw(",");
  w.ka("accessibilityControl", ep.accessibility_control);
  w.raw(",");
  w.ka("conformsTo", ep.conforms_to_raw);
  w.raw(",");
  w.ka("exemptions", ep.exemptions);
  w.raw(",");
  w.kb("certifiedBy", ep.has_certified_by);
  w.raw(",");
  w.kb("certifierCredential", ep.has_certifier_credential);
  w.raw(",");
  w.kb("certifierReport", ep.has_certifier_report);
  w.raw("}");
  w.raw(",");
  w.key("structure");
  w.raw("{");
  w.kn("manifest_items", ep.manifest_count);
  w.raw(",");
  w.kn("spine_items", ep.spine_count);
  w.raw(",");
  w.kn("xhtml_items", ep.xhtml_items);
  w.raw(",");
  w.kn("images", ep.images);
  w.raw(",");
  w.kn("audio", ep.audio);
  w.raw(",");
  w.kn("video", ep.video);
  w.raw(",");
  w.kn("smil", ep.smil);
  w.raw(",");
  w.kb("has_nav_item", ep.has_nav_item);
  w.raw(",");
  w.kb("has_media_overlays", ep.has_media_overlays);
  w.raw(",");
  w.kv("nav_path", ep.nav_path);
  w.raw(",");
  w.kv("ncx_path", ep.ncx_path);
  w.raw("}");
  w.raw(",");
  w.key("observed");
  w.raw("{");
  w.kb("toc", ep.obs.toc);
  w.raw(",");
  w.kv("toc_source", ep.obs.toc_source);
  w.raw(",");
  w.kb("landmarks", ep.obs.landmarks);
  w.raw(",");
  w.kb("page_list", ep.obs.page_list);
  w.raw(",");
  w.kn("page_list_links", ep.obs.page_list_links);
  w.raw(",");
  w.kn("pagebreaks", ep.obs.pagebreaks);
  w.raw(",");
  w.kn("headings", ep.obs.headings);
  w.raw(",");
  w.kn("heading_max_depth", ep.obs.heading_max_depth);
  w.raw(",");
  w.kn("xhtml_docs", ep.obs.xhtml_docs);
  w.raw(",");
  w.kn("xhtml_parsed", ep.obs.xhtml_parsed);
  w.raw(",");
  w.kn("docs_with_lang", ep.obs.docs_with_lang);
  w.raw(",");
  w.kn("images_total", ep.obs.images_total);
  w.raw(",");
  w.kn("images_with_alt", ep.obs.images_with_alt);
  w.raw(",");
  w.kn("images_missing_alt", ep.obs.images_missing_alt);
  w.raw(",");
  w.kn("images_decorative", ep.obs.images_decorative);
  w.raw(",");
  w.kn("mathml", ep.obs.mathml);
  w.raw(",");
  w.kn("svg", ep.obs.svg);
  w.raw(",");
  w.kn("aria_attrs", ep.obs.aria_attrs);
  w.raw(",");
  w.kn("elements_with_role", ep.obs.elements_with_role);
  w.raw(",");
  w.kn("tables", ep.obs.tables);
  w.raw(",");
  w.kn("tables_with_th", ep.obs.tables_with_th);
  w.raw(",");
  w.kn("scripts", ep.obs.scripts);
  w.raw(",");
  w.kn("audio_elements", ep.obs.audio_elements);
  w.raw(",");
  w.kn("video_elements", ep.obs.video_elements);
  w.raw(",");
  w.kn("smil_overlays", ep.obs.smil_overlays);
  w.raw(",");
  w.kb("fixed_layout", ep.obs.fixed_layout);
  w.raw(",");
  w.kb("viewport_blocks_zoom", ep.obs.viewport_blocks_zoom);
  w.raw(",");
  w.kb("all_spine_resolved", ep.obs.all_spine_resolved);
  w.raw(",");
  w.kn("spine_missing", ep.obs.spine_missing);
  w.raw("}");
  w.raw(",");
  w.ka("warnings", ep.warnings);
  w.raw("}");

  // ---- match ----
  w.raw(",");
  w.key("match");
  w.raw("{");
  w.kv("status", match_status);
  w.raw(",");
  w.kv("method", match_method);
  w.raw(",");
  if (match_idx >= 0) w.kn("product_index", match_idx); else { w.key("product_index"); w.raw("null"); }
  w.raw(",");
  w.kv("record_reference", prod ? prod->record_reference : "");
  w.raw(",");
  w.ka("onix_isbns", prod ? prod->isbns : std::vector<std::string>{});
  w.raw(",");
  w.ka("epub_isbns", ep.isbns);
  w.raw(",");
  w.kv("note", match_note);
  w.raw("}");

  // ---- matrix ----
  w.raw(",");
  w.key("matrix");
  w.raw("[");
  for (size_t i = 0; i < rows.size(); ++i) {
    const auto& r = rows[i];
    if (i) w.raw(",");
    w.raw("{");
    w.kv("key", r.def.key);
    w.raw(",");
    w.kv("label", r.def.label);
    w.raw(",");
    w.ka("onix_codes", r.def.onix);
    w.raw(",");
    w.ka("epub_values", r.def.epub);
    w.raw(",");
    w.kb("onix_claims", r.onix_claims);
    w.raw(",");
    w.kb("epub_declares", r.epub_declares);
    w.raw(",");
    w.kv("observed", obs_word(r.observed));
    w.raw(",");
    w.kv("status", r.status);
    w.raw(",");
    w.kv("severity", r.severity);
    w.raw(",");
    w.kv("detail", r.detail);
    w.raw("}");
  }
  w.raw("]");

  // ---- conformance ----
  w.raw(",");
  w.key("conformance");
  w.raw("{");
  w.kv("status", conf_status);
  w.raw(",");
  w.kv("severity", conf_sev);
  w.raw(",");
  w.kv("detail", conf_detail);
  w.raw(",");
  w.key("onix");
  w.raw("{\"spec\":");
  w.s(onix_conf.spec);
  w.raw(",\"wcag\":");
  w.s(onix_conf.wcag);
  w.raw(",\"level\":");
  w.s(onix_conf.level);
  w.raw(",\"claims\":");
  w.b(onix_conf_claims);
  w.raw(",\"codes\":");
  w.arr(onix_conf_codes);
  w.raw("},");
  w.key("epub");
  w.raw("{\"spec\":");
  w.s(epub_conf.spec);
  w.raw(",\"wcag\":");
  w.s(epub_conf.wcag);
  w.raw(",\"level\":");
  w.s(epub_conf.level);
  w.raw(",\"declares\":");
  w.b(epub_conf_declared);
  w.raw(",\"declared\":");
  w.arr(ep.conforms_to_raw);
  w.raw("}");
  w.raw("}");

  // ---- hazards ----
  w.raw(",");
  w.key("hazards");
  w.raw("{");
  w.kv("status", hazard_status);
  w.raw(",");
  w.kv("severity", hazard_sev);
  w.raw(",");
  w.kv("detail", hazard_detail);
  w.raw(",");
  w.ka("onix_codes", prod ? prod->hazards : std::vector<std::string>{});
  w.raw(",");
  w.kv("onix_state", hazard_onix_state);
  w.raw(",");
  w.ka("epub_values", ep.accessibility_hazard);
  w.raw(",");
  w.kv("epub_state", hazard_epub_state);
  w.raw(",");
  w.ka("mismatches", hazard_mismatches);
  w.raw("}");

  // ---- issues ----
  w.raw(",");
  w.key("issues");
  w.raw("[");
  for (size_t i = 0; i < issues.size(); ++i) {
    const auto& it = issues[i];
    if (i) w.raw(",");
    w.raw("{");
    w.kv("id", it.id);
    w.raw(",");
    w.kv("severity", it.severity);
    w.raw(",");
    w.kv("area", it.area);
    w.raw(",");
    w.kv("title", it.title);
    w.raw(",");
    w.kv("detail", it.detail);
    w.raw(",");
    w.kv("suggestion", it.suggestion);
    w.raw(",");
    w.ka("evidence", it.evidence);
    w.raw("}");
  }
  w.raw("]");

  // ---- repairs ----
  w.raw(",");
  w.key("repairs");
  w.raw("[");
  for (size_t i = 0; i < repairs_out.size(); ++i) {
    const auto& rp = repairs_out[i];
    if (i) w.raw(",");
    w.raw("{");
    w.kv("id", rp.id);
    w.raw(",");
    w.kv("target", rp.target);
    w.raw(",");
    w.kv("title", rp.title);
    w.raw(",");
    w.kv("rationale", rp.rationale);
    w.raw(",");
    w.kv("snippet", rp.snippet);
    w.raw(",");
    w.kv("safety", rp.safety);
    w.raw("}");
  }
  w.raw("]");

  // ---- summary ----
  w.raw(",");
  w.key("summary");
  w.raw("{");
  w.kn("errors", errors);
  w.raw(",");
  w.kn("warnings", warnings);
  w.raw(",");
  w.kn("infos", infos);
  w.raw(",");
  w.kn("passes", passes);
  w.raw(",");
  w.kn("score", score);
  w.raw(",");
  w.kv("verdict", verdict);
  w.raw(",");
  w.kn("claims_checked", claims_checked);
  w.raw(",");
  w.kn("claims_supported", claims_supported);
  w.raw(",");
  w.kn("claims_unsupported", claims_unsupported);
  w.raw(",");
  w.kn("claims_unverifiable", claims_unverifiable);
  w.raw("}");

  // ---- limits ----
  w.raw(",");
  w.ka("limits", limits);
  w.raw("}");
  return w.o;
}

}  // namespace

std::string audit_to_json(const std::string& onix_xml, const std::string& epub_zip, const XsdSet* xsd) {
  return build_report(onix_xml, epub_zip, xsd);
}

std::string rules_catalogue_json() {
  W w;
  w.raw("{\"schema\":\"booka11y-bridge/rules/1.0\",\"ruleset\":\"2026-12-22\",\"rules\":[");
  struct R {
    const char* id;
    const char* sev;
    const char* area;
    const char* title;
  };
  static const R rs[] = {
      {"ONIX_XML_PARSE", "error", "onix", "ONIX message is not well-formed XML"},
      {"ONIX_VERSION_UNSUPPORTED", "error", "onix", "Unsupported ONIX release"},
      {"ONIX_NO_PRODUCTS", "error", "onix", "ONIX message contains no Product"},
      {"ONIX_XSD_INVALID", "error", "onix", "ONIX message fails XSD validation"},
      {"ONIX_XSD_SKIPPED", "warning", "onix", "XSD validation skipped for unknown namespace"},
      {"ONIX_XSD_NOT_RUN", "info", "onix", "XSD validation not run"},
      {"ONIX_NO_A11Y_CODE", "warning", "onix", "ONIX product lacks List 196 accessibility metadata"},
      {"ONIX_UNKNOWN_A11Y_CODE", "error", "onix", "Unknown List 196 code"},
      {"ONIX_INVALID_HAZARD_CODE", "error", "onix", "Type 12 value is not an accessibility hazard code"},
      {"ONIX_CONFORMANCE_WITHOUT_CERTIFIER", "warning", "onix", "Conformance claim has no certifier (code 90)"},
      {"ONIX_CONFORMANCE_WITHOUT_DATE", "info", "onix", "Conformance claim has no assessment date (code 91)"},
      {"ONIX_EAA_EXCEPTION_CONFLICT", "warning", "onix", "EAA exception combined with conformance claim"},
      {"ONIX_DUPLICATE_FEATURE", "info", "onix", "Duplicate List 196 code"},
      {"ONIX_ISBN_INVALID", "warning", "onix", "ISBN checksum/length failure"},
      {"ONIX_SUMMARY_EMPTY", "warning", "onix", "List 196 code 00 without description"},
      {"ONIX_PDF_CONFORMANCE_ON_EPUB", "warning", "onix", "PDF/UA code on an EPUB product"},
      {"EPUB_PACKAGE_INVALID", "error", "epub", "EPUB container could not be analysed"},
      {"EPUB_VERSION_UNSUPPORTED", "warning", "epub", "EPUB package version is not 3.x"},
      {"META_REQUIRED_MISSING", "error", "epub", "Required EPUB accessibility metadata missing"},
      {"META_RECOMMENDED_MISSING", "info", "epub", "Recommended EPUB accessibility metadata missing"},
      {"META_INVALID_VALUE", "warning", "epub", "Accessibility metadata value outside vocabulary"},
      {"META_HAZARD_TYPO", "warning", "epub", "Misspelled accessibility hazard value"},
      {"META_DUPLICATE_CONFLICT", "warning", "epub", "Conflicting 'none' and specific values"},
      {"META_DISCOURAGED", "info", "epub", "Discouraged accessibilityAPI/Control properties"},
      {"META_CERTIFIER_INCOMPLETE", "info", "epub", "CertifiedBy without credential or report"},
      {"META_CONFORMS_MISSING", "warning", "epub", "No dcterms:conformsTo statement"},
      {"META_CONFORMS_UNRECOGNIZED", "warning", "epub", "Unrecognised dcterms:conformsTo"},
      {"EPUB_CONTENT_WARNING", "warning", "epub", "Some content documents could not be read"},
      {"EPUB_CONTENT_IMG_NO_ALT", "warning", "epub", "Images without alt text in spine content"},
      {"EPUB_CONTENT_NAV_MISSING", "warning", "epub", "EPUB 3 nav document missing"},
      {"EPUB_CONTENT_NAV_TOC_MISSING", "warning", "epub", "Nav document has no toc"},
      {"EPUB_CONTENT_LANG_MISSING", "info", "epub", "Not every content document declares a language"},
      {"CROSS_MATCH_AMBIGUOUS", "info", "cross", "Several ONIX products share the EPUB ISBN"},
      {"CROSS_MATCHED_BY_TITLE", "info", "cross", "Matched by title only"},
      {"CROSS_NO_ISBN_MATCH", "error", "cross", "ONIX and EPUB do not describe the same product"},
      {"CROSS_CLAIM_UNSUPPORTED", "error", "cross", "ONIX feature claim contradicted by EPUB content"},
      {"CROSS_CLAIM_PARTIAL", "warning", "cross", "ONIX feature claim only partially supported"},
      {"CROSS_FEATURE_UNDECLARED_IN_EPUB", "warning", "cross", "ONIX claim supported by content but missing from EPUB metadata"},
      {"CROSS_FEATURE_UNDECLARED", "warning", "cross", "EPUB feature not reflected in ONIX"},
      {"CROSS_EPUB_CLAIM_UNSUPPORTED", "warning", "cross", "EPUB metadata claims feature unsupported by content"},
      {"CROSS_FEATURE_UNDECLARED_BOTH", "info", "cross", "Feature observed but declared in neither file"},
      {"CROSS_CLAIM_UNVERIFIED", "info", "cross", "ONIX claims not verifiable from the package"},
      {"CROSS_CONFORMANCE_UNDECLARED", "info", "cross", "No conformance profile declared"},
      {"CROSS_CONFORMANCE_OVERCLAIM", "error", "cross", "ONIX conformance overstates EPUB declaration"},
      {"CROSS_CONFORMANCE_MISSING_ONIX", "warning", "cross", "EPUB conformance missing from ONIX"},
      {"CROSS_CONFORMANCE_UNDERCLAIM", "warning", "cross", "ONIX conformance understates EPUB declaration"},
      {"CROSS_INACCESSIBLE_CONFLICT", "warning", "cross", "ONIX 'inaccessible' combined with EPUB conformance"},
      {"CROSS_HAZARD_MISSING_ONIX", "warning", "cross", "No ONIX hazard metadata"},
      {"CROSS_HAZARD_MISSING_EPUB", "warning", "cross", "ONIX hazards missing from EPUB"},
      {"CROSS_HAZARD_MISMATCH", "error", "cross", "ONIX and EPUB hazards contradict"},
      {"CROSS_HAZARD_INCONSISTENT", "warning", "cross", "ONIX and EPUB hazards differ in certainty"},
      {"CROSS_SUMMARY_MISSING_ONIX", "warning", "cross", "EPUB accessibility summary missing from ONIX"},
      {"CROSS_SUMMARY_MISSING_EPUB", "warning", "cross", "ONIX accessibility summary missing from EPUB"},
  };
  for (size_t i = 0; i < sizeof(rs) / sizeof(rs[0]); ++i) {
    if (i) w.raw(",");
    w.raw("{");
    w.kv("id", rs[i].id);
    w.raw(",");
    w.kv("severity", rs[i].sev);
    w.raw(",");
    w.kv("area", rs[i].area);
    w.raw(",");
    w.kv("title", rs[i].title);
    w.raw("}");
  }
  w.raw("]}");
  return w.o;
}

}  // namespace bn
