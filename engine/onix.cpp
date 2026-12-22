// ONIX 3.0 / 3.1 BookProduct message analysis.
#include "onix.hpp"

#include <map>
#include <set>

#include "common.hpp"
#include "dom.hpp"
#include "shortmap.inc"

namespace bn {

namespace {

struct CodeInfo {
  const char* code;
  const char* label;
  bool feature;
};

const CodeInfo kList196[] = {
    {"00", "Accessibility summary", false},
    {"01", "LIA Compliance Scheme", false},
    {"02", "EPUB Accessibility Specification 1.0 A", false},
    {"03", "EPUB Accessibility Specification 1.0 AA", false},
    {"04", "EPUB Accessibility Specification 1.1", false},
    {"05", "PDF/UA-1", false},
    {"06", "PDF/UA-2", false},
    {"08", "Unknown accessibility", false},
    {"09", "Inaccessible, or known limited accessibility", false},
    {"10", "No reading system accessibility options actively disabled", true},
    {"11", "Table of contents navigation", true},
    {"12", "Index navigation", true},
    {"13", "Single logical reading order", true},
    {"14", "Short alternative textual descriptions", true},
    {"15", "Full alternative textual descriptions", true},
    {"16", "Visualized data also available as non-graphical data", true},
    {"17", "Accessible math content as MathML", true},
    {"18", "Accessible chemistry content as ChemML", true},
    {"19", "Print-equivalent page numbering", true},
    {"20", "Synchronized pre-recorded audio", true},
    {"21", "Text-to-speech hinting provided", true},
    {"22", "Language tagging provided", true},
    {"24", "Dyslexia readability", true},
    {"25", "Use of color is not sole means of conveying information", true},
    {"26", "Use of high contrast between text and background color", true},
    {"27", "Use of high contrast between foreground and background audio", true},
    {"28", "Full alternative audio descriptions", true},
    {"29", "Next / Previous structural navigation", true},
    {"30", "ARIA roles provided", true},
    {"31", "Accessible controls provided", true},
    {"32", "Landmark navigation", true},
    {"34", "Accessible chemistry content (as MathML)", true},
    {"35", "Accessible math content (as LaTeX)", true},
    {"36", "Appearance of all textual content can be modified", true},
    {"37", "Use of ultra-high contrast between text foreground and background", true},
    {"38", "Unusual words or abbreviations explained", true},
    {"39", "Supplementary material to an audiobook is accessible", true},
    {"40", "Link purposes clear", true},
    {"41", "Page list navigation", true},
    {"51", "All non-decorative content supports reading via pre-recorded audio", true},
    {"52", "All non-decorative content supports reading without sight", true},
    {"53", "Described math content", true},
    {"54", "Accessible chemistry content (as LaTeX)", true},
    {"75", "EAA exception 1 - Micro-enterprises", false},
    {"76", "EAA exception 2 - Disproportionate burden", false},
    {"77", "EAA exception 3 - Fundamental alteration", false},
    {"80", "WCAG v2.0", false},
    {"81", "WCAG v2.1", false},
    {"82", "WCAG v2.2", false},
    {"84", "WCAG level A", false},
    {"85", "WCAG level AA", false},
    {"86", "WCAG level AAA", false},
    {"88", "Certifier credentialled by (name)", false},
    {"89", "Certifier credentialled by (URL)", false},
    {"90", "Compliance certification by (name)", false},
    {"91", "Latest accessibility assessment date", false},
    {"92", "Accessibility addendum", false},
    {"93", "Compliance certification by (URL)", false},
    {"94", "Compliance web page for detailed accessibility information", false},
    {"95", "Trusted intermediary's web page for detailed accessibility information", false},
    {"96", "Publisher's web page for detailed accessibility information", false},
    {"97", "Compatibility tested", false},
    {"98", "Trusted Intermediary contact", false},
    {"99", "Publisher contact for further accessibility information", false},
};

const std::map<std::string, std::string>& hazard_labels() {
  static const std::map<std::string, std::string> m = {
      {"00", "No known hazards or warnings"},
      {"13", "WARNING - Flashing hazard"},
      {"14", "No flashing hazard warning necessary"},
      {"15", "WARNING - Sound hazard"},
      {"16", "No sound hazard warning necessary"},
      {"17", "WARNING - Motion simulation hazard"},
      {"18", "No motion simulation hazard warning necessary"},
      {"24", "Flashing risk unknown"},
      {"25", "Sound risk unknown"},
      {"26", "Motion simulation risk unknown"},
  };
  return m;
}

const CodeInfo* find196(const std::string& c) {
  for (const auto& x : kList196)
    if (c == x.code) return &x;
  return nullptr;
}

void normalize_short_dom(xb::Node* n) {
  if (!n) return;
  if (n->type == xb::Node::Element) {
    auto it = kShortToRef.find(n->local);
    if (it != kShortToRef.end()) n->local = it->second;
  }
  for (xb::Node* c : n->children) normalize_short_dom(c);
}

std::string first_desc_text(const xb::Node* n, const std::string& local) {
  auto v = descendants(n, local);
  for (auto* e : v) {
    std::string t = trim(text_of(e));
    if (!t.empty()) return t;
  }
  return "";
}

}  // namespace

bool is_valid_list196(const std::string& code) { return find196(code) != nullptr; }

bool is_a11y_hazard_code(const std::string& code) { return hazard_labels().count(code) > 0; }

std::string list196_label(const std::string& code) {
  const CodeInfo* ci = find196(code);
  return ci ? ci->label : std::string("Unknown code");
}

std::string hazard_label(const std::string& code) {
  auto it = hazard_labels().find(code);
  return it == hazard_labels().end() ? std::string("Unknown hazard code") : it->second;
}

bool is_observable_feature(const std::string& code) {
  // Feature claims the engine attempts to verify against EPUB content.
  static const std::set<std::string> obs = {"11", "13", "14", "17", "19", "20", "22", "29", "30", "32", "36", "41"};
  return obs.count(code) > 0;
}

bool parse_onix(const std::string& xml, OnixParse& out) {
  out = OnixParse();
  if (xml.size() > 64u * 1024 * 1024) {
    out.error = "ONIX input exceeds the 64 MB limit";
    return false;
  }
  xb::Document doc;
  std::string err;
  int line = 0, col = 0;
  if (!xb::parse_xml(xml, doc, err, line, col, /*allow_doctype=*/false)) {
    out.error = err;
    out.line = line;
    out.col = col;
    return false;
  }
  xb::Node* root = doc.document_element();
  out.ns = root ? root->uri : std::string();
  out.format = out.ns.find("/short") != std::string::npos ? "short" : "reference";
  bool root_ok = root && (root->local == "ONIXMessage" || (out.format == "short" && root->local == "ONIXmessage"));
  if (!root_ok) {
    out.error = "root element is not ONIXMessage";
    out.line = root ? root->line : 1;
    return false;
  }
  out.release = attr(root, "release");
  if (out.format == "short") {
    root->local = "ONIXMessage";  // short-tag root is spelled ONIXmessage in the XSD
    normalize_short_dom(root);
  }

  auto product_nodes = children_named(root, "Product");
  for (xb::Node* pn : product_nodes) {
    OnixProduct p;
    p.record_reference = trim(child_text(pn, "RecordReference"));

    // ---- identifiers ----
    for (xb::Node* pid : children_named(pn, "ProductIdentifier")) {
      std::string type = trim(child_text(pid, "ProductIDType"));
      std::string val = trim(child_text(pid, "IDValue"));
      if (type == "15" || type == "02") {
        p.isbns_raw.push_back(val);
        std::string n = normalize_isbn(val);
        if (!n.empty() && !contains(p.isbns, n)) p.isbns.push_back(n);
      }
    }

    // ---- title ----
    for (xb::Node* td : descendants(pn, "TitleDetail")) {
      std::string tt = trim(child_text(td, "TitleType"));
      std::string tx = first_desc_text(td, "TitleText");
      if (tt == "01" && !tx.empty()) {
        p.title = tx;
        break;
      }
    }
    if (p.title.empty()) p.title = first_desc_text(pn, "TitleText");

    xb::Node* dd = first_child(pn, "DescriptiveDetail");
    if (dd) {
      p.product_form = trim(child_text(dd, "ProductForm"));
      std::vector<xb::Node*> pffs;
      collect_desc(pn, "ProductFormFeature", pffs);
      std::set<std::string> seen_codes, seen_haz;
      for (xb::Node* f : pffs) {
        OnixPff x;
        x.type = trim(child_text(f, "ProductFormFeatureType"));
        x.value = trim(child_text(f, "ProductFormFeatureValue"));
        x.description = trim(child_text(f, "ProductFormFeatureDescription"));
        x.line = f->line;
        p.pffs.push_back(x);
        if (x.type == "09") {
          if (seen_codes.insert(x.value).second) {
            p.a11y_codes.push_back(x.value);
            const CodeInfo* ci = find196(x.value);
            if (ci && ci->feature) p.feature_codes.push_back(x.value);
            if (x.value == "00") {
              p.has_summary = true;
              if (p.summary.empty()) p.summary = x.description;
            }
            if (x.value == "90" && p.certifier.empty()) p.certifier = x.description;
            if (x.value == "88" && p.credential.empty()) p.credential = x.description;
            if (x.value == "94" && p.certifier_report.empty()) p.certifier_report = x.description;
            if (x.value == "91" && p.assessment_date.empty()) p.assessment_date = x.description;
            if (x.value == "75" || x.value == "76" || x.value == "77") p.exemptions.push_back(x.value);
            if (x.value == "02" || x.value == "03" || x.value == "04" || x.value == "05" || x.value == "06" || x.value == "01")
              p.conformance.push_back(x.value);
            if (x.value == "80" || x.value == "81" || x.value == "82") p.wcag_versions.push_back(x.value);
            if (x.value == "84" || x.value == "85" || x.value == "86") p.wcag_levels.push_back(x.value);
          }
        } else if (x.type == "12") {
          p.has_hazard_type12 = true;
          if (seen_haz.insert(x.value).second) p.hazards.push_back(x.value);
        } else if (x.type == "15" || x.type == "10") {
          if (p.format_version_code.empty()) p.format_version_code = x.value;
        }
      }
    }
    out.products.push_back(std::move(p));
  }
  out.ok = true;
  return true;
}

}  // namespace bn
