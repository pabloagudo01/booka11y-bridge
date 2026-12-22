// EPUB 3 package + content observation for accessibility cross-audits.
#include "epub.hpp"

#include <map>
#include <set>

#include "common.hpp"
#include "dom.hpp"
#include "zip.hpp"

namespace bn {

namespace {

std::string pct_decode(const std::string& s) {
  std::string o;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '%' && i + 2 < s.size() && std::isxdigit((unsigned char)s[i + 1]) && std::isxdigit((unsigned char)s[i + 2])) {
      auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (std::tolower(c) - 'a' + 10); };
      o += (char)(hex(s[i + 1]) * 16 + hex(s[i + 2]));
      i += 2;
    } else {
      o += s[i];
    }
  }
  return o;
}

// Resolves an OPF-relative href to a ZIP entry path, rejecting traversal outside the archive.
std::string resolve_href(const std::string& base_dir, const std::string& href) {
  std::string h = href;
  size_t frag = h.find_first_of("#?");
  if (frag != std::string::npos) h = h.substr(0, frag);
  if (h.empty() || h.find("://") != std::string::npos || starts_with(h, "data:")) return "";
  h = pct_decode(h);
  std::vector<std::string> parts;
  std::string joined = (h[0] == '/') ? h.substr(1) : (base_dir.empty() ? h : base_dir + "/" + h);
  std::string cur;
  for (size_t i = 0; i <= joined.size(); ++i) {
    char c = i < joined.size() ? joined[i] : '/';
    if (c == '/') {
      if (cur == "..") {
        if (parts.empty()) return "";  // path traversal outside container
        parts.pop_back();
      } else if (!cur.empty() && cur != ".") {
        parts.push_back(cur);
      }
      cur.clear();
    } else {
      cur += c;
    }
  }
  return join(parts, "/");
}

std::string dir_of(const std::string& path) {
  size_t p = path.find_last_of('/');
  return p == std::string::npos ? "" : path.substr(0, p);
}

bool has_prop_token(const std::string& props, const std::string& t) {
  for (const auto& x : split_ws(props))
    if (x == t) return true;
  return false;
}

bool is_decorative(const xb::Node* el) {
  std::string role = lower(trim(attr(el, "role")));
  if (role == "presentation" || role == "none") return true;
  std::string ah = lower(trim(attr(el, "aria-hidden")));
  return ah == "true";
}

void scan_doc(const xb::Node* n, EpubObserved& o, bool root) {
  if (!n) return;
  if (n->type != xb::Node::Element) return;
  if (root) {
    // language tagging on the root <html> element
    if (!trim(attr(n, "lang")).empty()) o.docs_with_lang++;
  }
  const std::string& ln = n->local;
  if (ln == "img") {
    o.images_total++;
    std::string alt = trim(attr(n, "alt"));
    if (has_attr(n, "alt") && !alt.empty()) {
      o.images_with_alt++;
    } else if (is_decorative(n)) {
      o.images_decorative++;
    } else {
      o.images_missing_alt++;
    }
  } else if (ln == "svg") {
    o.svg++;
  } else if (ln == "math") {
    o.mathml++;
  } else if (ln.size() == 2 && ln[0] == 'h' && ln[1] >= '1' && ln[1] <= '6') {
    o.headings++;
    int d = ln[1] - '0';
    if (d > o.heading_max_depth) o.heading_max_depth = d;
  } else if (ln == "audio") {
    o.audio_elements++;
  } else if (ln == "video") {
    o.video_elements++;
  } else if (ln == "script") {
    o.scripts++;
  } else if (ln == "table") {
    o.tables++;
    std::vector<xb::Node*> ths;
    collect_desc(n, "th", ths);
    if (!ths.empty()) o.tables_with_th++;
  } else if (ln == "meta") {
    std::string nm = lower(trim(attr(n, "name")));
    std::string ct = lower(attr(n, "content"));
    if (nm == "viewport" && ct.find("user-scalable=no") != std::string::npos) o.viewport_blocks_zoom = true;
  }
  if (type_token_has(n, "pagebreak") || lower(trim(attr(n, "role"))) == "doc-pagebreak") o.pagebreaks++;
  for (xb::Node* a : n->attrs) {
    if (starts_with(a->local, "aria-")) o.aria_attrs++;
  }
  if (!trim(attr(n, "role")).empty()) o.elements_with_role++;
  for (xb::Node* c : n->children) scan_doc(c, o, false);
}

const std::map<std::string, std::string>& known_conforms_strings() {
  static const std::map<std::string, std::string> m = {
      {"epub accessibility 1.1 - wcag 2.0 level a", "1.1|2.0|A"},
      {"epub accessibility 1.1 - wcag 2.0 level aa", "1.1|2.0|AA"},
      {"epub accessibility 1.1 - wcag 2.0 level aaa", "1.1|2.0|AAA"},
      {"epub accessibility 1.1 - wcag 2.1 level a", "1.1|2.1|A"},
      {"epub accessibility 1.1 - wcag 2.1 level aa", "1.1|2.1|AA"},
      {"epub accessibility 1.1 - wcag 2.1 level aaa", "1.1|2.1|AAA"},
      {"epub accessibility 1.1 - wcag 2.2 level a", "1.1|2.2|A"},
      {"epub accessibility 1.1 - wcag 2.2 level aa", "1.1|2.2|AA"},
      {"epub accessibility 1.1 - wcag 2.2 level aaa", "1.1|2.2|AAA"},
      {"epub accessibility 1.0 - wcag 2.0 level a", "1.0|2.0|A"},
      {"epub accessibility 1.0 - wcag 2.0 level aa", "1.0|2.0|AA"},
      {"epub accessibility 1.0 - wcag 2.0 level aaa", "1.0|2.0|AAA"},
  };
  return m;
}

}  // namespace

bool parse_epub_conforms(const std::string& raw, EpubConforms& out) {
  out = EpubConforms();
  out.raw = trim(raw);
  std::string lo = lower(out.raw);
  auto it = known_conforms_strings().find(lo);
  if (it != known_conforms_strings().end()) {
    std::vector<std::string> p;
    std::string cur;
    for (char c : it->second) {
      if (c == '|') {
        p.push_back(cur);
        cur.clear();
      } else {
        cur += c;
      }
    }
    p.push_back(cur);
    out.recognized = true;
    out.spec = p[0];
    out.wcag = p[1];
    out.level = p[2];
    return true;
  }
  // Legacy IDPF 1.0 conformance URLs (EPUB Accessibility 1.0, WCAG 2.0).
  if (lo.find("accessibility-20170105.html#wcag-") != std::string::npos) {
    std::string tail = lo.substr(lo.find("#wcag-") + 6);
    out.recognized = true;
    out.spec = "1.0";
    out.wcag = "2.0";
    if (tail == "a") out.level = "A";
    else if (tail == "aa") out.level = "AA";
    else if (tail == "aaa") out.level = "AAA";
    else out.recognized = false;
    return out.recognized;
  }
  return false;
}

bool analyze_epub(const std::string& zip_bytes, EpubParse& out) {
  out = EpubParse();
  ZipArchive zip;
  std::string err;
  if (!zip.open(zip_bytes, err)) {
    out.error = err;
    return false;
  }
  out.zip_ok = true;

  std::string cont, cerr;
  if (!zip.read("META-INF/container.xml", cont, cerr, 1024 * 1024)) {
    out.error = "META-INF/container.xml: " + cerr;
    return false;
  }
  xb::Document cdoc;
  std::string xerr;
  int l = 0, c = 0;
  if (!xb::parse_xml(cont, cdoc, xerr, l, c)) {
    out.error = "META-INF/container.xml is not well-formed XML: " + xerr;
    return false;
  }
  std::string opf_path;
  for (xb::Node* rf : descendants(cdoc.document_element(), "rootfile")) {
    std::string mt = attr(rf, "media-type");
    std::string fp = attr(rf, "full-path");
    if (!fp.empty() && (mt.empty() || mt.find("oebps-package+xml") != std::string::npos)) {
      opf_path = fp;
      break;
    }
  }
  if (opf_path.empty()) {
    out.error = "container.xml declares no OEBPS package document (rootfile)";
    return false;
  }
  out.opf_path = opf_path;
  out.opf_dir = dir_of(opf_path);

  std::string opf, oerr;
  if (!zip.read(opf_path, opf, oerr)) {
    out.error = "package document " + opf_path + ": " + oerr;
    return false;
  }
  xb::Document doc;
  if (!xb::parse_xml(opf, doc, xerr, l, c)) {
    out.error = "package document is not well-formed XML at line " + std::to_string(l) + ": " + xerr;
    return false;
  }
  xb::Node* pkg = doc.document_element();
  if (!pkg || pkg->local != "package") {
    out.error = "package document root element is not <package>";
    return false;
  }
  out.package_version = attr(pkg, "version");
  out.unique_identifier = attr(pkg, "unique-identifier");
  xb::Node* md = first_child(pkg, "metadata");
  if (!md) {
    out.error = "package document has no <metadata>";
    return false;
  }

  // ---- raw metadata collection ----
  std::vector<std::pair<std::string, std::string>> id_values;  // (id, text)
  std::map<std::string, std::string> id_isbn_scheme;
  for (xb::Node* c1 : child_elements(md)) {
    if (c1->local == "identifier") {
      id_values.emplace_back(attr(c1, "id"), trim(text_of(c1)));
    } else if (c1->local == "title" && out.title.empty()) {
      out.title = trim(text_of(c1));
    } else if (c1->local == "language") {
      std::string v = trim(text_of(c1));
      if (!v.empty()) out.languages.push_back(v);
    } else if (c1->local == "creator") {
      std::string v = trim(text_of(c1));
      if (!v.empty()) out.creators.push_back(v);
    } else if (c1->local == "meta") {
      EpubMeta m;
      m.property = trim(attr(c1, "property"));
      m.refines = trim(attr(c1, "refines"));
      m.scheme = trim(attr(c1, "scheme"));
      m.id = trim(attr(c1, "id"));
      if (m.property.empty()) {
        // EPUB 2 style <meta name="..." content="..."/>
        m.property = trim(attr(c1, "name"));
        m.value = trim(attr(c1, "content"));
      } else {
        m.value = trim(text_of(c1));
      }
      out.metas.push_back(m);
    }
  }
  for (const auto& m : out.metas) {
    if (m.property == "identifier-type" && m.refines.size() > 1 && m.refines[0] == '#') {
      std::string ref = m.refines.substr(1);
      bool codelist5 = lower(m.scheme).find("codelist5") != std::string::npos || m.scheme.empty() && (m.value == "15" || m.value == "02");
      if (codelist5) id_isbn_scheme[ref] = m.value;
    }
  }
  for (const auto& iv : id_values) {
    out.identifiers.push_back(iv.second);
    std::string v = iv.second;
    std::string lo = lower(v);
    std::string cand = v;
    if (starts_with(lo, "urn:isbn:")) cand = v.substr(9);
    else if (starts_with(lo, "isbn:")) cand = v.substr(5);
    auto sit = id_isbn_scheme.find(iv.first);
    if (sit != id_isbn_scheme.end()) {
      out.isbns_raw.push_back(cand);
      std::string n = normalize_isbn(cand);
      if (!n.empty() && !contains(out.isbns, n)) out.isbns.push_back(n);
    } else if (starts_with(lo, "urn:isbn:") || starts_with(lo, "isbn:")) {
      std::string n = normalize_isbn(cand);
      if (!n.empty() && !contains(out.isbns, n)) out.isbns.push_back(n);
      else out.isbns_raw.push_back(cand);
    } else {
      std::string n = normalize_isbn(cand);
      // Bare identifiers are only treated as ISBNs when they validate (13 digits 978/979 or 10-digit check).
      if (!n.empty() && (cand.find_first_of("0123456789") == 0) && cand.size() >= 10) {
        if (!contains(out.isbns, n)) out.isbns.push_back(n);
      }
    }
  }

  bool first_conforms = true;
  for (const auto& m : out.metas) {
    const std::string& p = m.property;
    const std::string& v = m.value;
    if (p == "schema:accessMode") out.access_mode.push_back(v);
    else if (p == "schema:accessModeSufficient") out.access_mode_sufficient.push_back(v);
    else if (p == "schema:accessibilityFeature") out.accessibility_feature.push_back(v);
    else if (p == "schema:accessibilityHazard") out.accessibility_hazard.push_back(v);
    else if (p == "schema:accessibilitySummary") out.accessibility_summary.push_back(v);
    else if (p == "schema:accessibilityAPI") out.accessibility_api.push_back(v);
    else if (p == "schema:accessibilityControl") out.accessibility_control.push_back(v);
    else if (p == "a11y:certifiedBy") out.has_certified_by = true;
    else if (p == "a11y:certifierCredential") out.has_certifier_credential = true;
    else if (p == "a11y:certifierReport") out.has_certifier_report = true;
    else if (p == "a11y:exemption") out.exemptions.push_back(v);
    else if (p == "dcterms:conformsTo") {
      out.conforms_to_raw.push_back(v);
      EpubConforms cf;
      parse_epub_conforms(v, cf);
      out.conforms.push_back(cf);
    } else if (p == "dcterms:modified" || p == "modified") {
      if (out.modified.empty()) out.modified = v;
    } else if (p == "rendition:layout") {
      if (lower(v).find("pre-paginated") != std::string::npos) out.obs.fixed_layout = true;
    } else if (p == "fixed-layout" && (lower(v) == "true" || lower(v) == "yes")) {
      out.obs.fixed_layout = true;
    }
    (void)first_conforms;
  }
  // <link rel="dcterms:conformsTo" href="..."/> in metadata
  for (xb::Node* c1 : child_elements(md)) {
    if (c1->local == "link") {
      std::string rel = lower(attr(c1, "rel"));
      std::string href = attr(c1, "href");
      if (rel.find("dcterms:conformsto") != std::string::npos && !href.empty()) {
        out.conforms_to_raw.push_back(href);
        EpubConforms cf;
        parse_epub_conforms(href, cf);
        out.conforms.push_back(cf);
      }
    }
  }

  // ---- manifest ----
  struct Item {
    std::string id, href, path, media_type, properties;
  };
  std::vector<Item> items;
  std::map<std::string, size_t> byid;
  xb::Node* man = first_child(pkg, "manifest");
  if (man) {
    for (xb::Node* it : children_named(man, "item")) {
      Item x;
      x.id = attr(it, "id");
      x.href = attr(it, "href");
      x.path = resolve_href(out.opf_dir, x.href);
      x.media_type = lower(trim(attr(it, "media-type")));
      x.properties = attr(it, "properties");
      items.push_back(x);
      byid[x.id] = items.size() - 1;
    }
  }
  out.manifest_count = (int)items.size();
  for (const auto& it : items) {
    if (it.media_type == "application/xhtml+xml") out.xhtml_items++;
    else if (starts_with(it.media_type, "image/")) out.images++;
    else if (starts_with(it.media_type, "audio/")) out.audio++;
    else if (starts_with(it.media_type, "video/")) out.video++;
    else if (it.media_type == "application/smil+xml") out.smil++;
    else if (it.media_type == "application/x-dtbncx+xml") {
      out.has_ncx = true;
      out.ncx_path = it.path;
    }
    if (has_prop_token(it.properties, "nav")) {
      out.has_nav_item = true;
      out.nav_path = it.path;
    }
    if (has_prop_token(it.properties, "scripted")) out.scripted_items++;
    if (has_prop_token(it.properties, "media-overlay")) out.has_media_overlays = true;
  }
  out.obs.smil_overlays = out.smil;

  // ---- spine ----
  struct SpineRef {
    std::string idref, media_overlay;
    bool linear = true;
  };
  std::vector<SpineRef> spine;
  xb::Node* spine_el = first_child(pkg, "spine");
  if (spine_el) {
    if (out.ncx_path.empty()) {
      std::string toc = attr(spine_el, "toc");
      auto sit = byid.find(toc);
      if (sit != byid.end() && items[sit->second].media_type == "application/x-dtbncx+xml") {
        out.has_ncx = true;
        out.ncx_path = items[sit->second].path;
      }
    }
    for (xb::Node* ir : children_named(spine_el, "itemref")) {
      SpineRef r;
      r.idref = attr(ir, "idref");
      r.linear = lower(attr(ir, "linear")) != "no";
      r.media_overlay = attr(ir, "media-overlay");
      if (!r.media_overlay.empty()) out.has_media_overlays = true;
      spine.push_back(r);
    }
  }
  out.spine_count = (int)spine.size();
  out.obs.spine_missing = 0;
  for (const auto& r : spine) {
    auto sit = byid.find(r.idref);
    if (sit == byid.end()) {
      out.obs.spine_missing++;
      out.warnings.push_back("spine item '" + r.idref + "' references a manifest id that does not exist");
      continue;
    }
    const Item& it = items[sit->second];
    if (!it.path.empty() && !zip.has(it.path)) {
      out.obs.spine_missing++;
      out.warnings.push_back("spine item '" + r.idref + "' references missing file " + it.path);
    }
  }
  out.obs.all_spine_resolved = out.spine_count > 0 && out.obs.spine_missing == 0;

  // ---- navigation document ----
  if (out.has_nav_item && !out.nav_path.empty()) {
    std::string nav;
    if (zip.read(out.nav_path, nav, err)) {
      xb::Document nd;
      if (xb::parse_xml(nav, nd, xerr, l, c)) {
        for (xb::Node* nv : descendants(nd.document_element(), "nav")) {
          bool is_toc = type_token_has(nv, "toc");
          if (is_toc) {
            std::vector<xb::Node*> as;
            collect_desc(nv, "a", as);
            if (!as.empty() || !descendants(nv, "li").empty()) {
              out.obs.toc = true;
              out.obs.toc_source = "nav";
            }
          }
          if (type_token_has(nv, "landmarks")) out.obs.landmarks = true;
          if (type_token_has(nv, "page-list")) {
            out.obs.page_list = true;
            out.obs.page_list_links += (int)descendants(nv, "a").size();
          }
        }
      } else {
        out.warnings.push_back("navigation document " + out.nav_path + " is not well-formed XML: " + xerr);
      }
    } else {
      out.warnings.push_back("navigation document " + out.nav_path + " could not be read: " + err);
    }
  }
  if (!out.obs.toc && out.has_ncx && !out.ncx_path.empty()) {
    std::string ncx;
    if (zip.read(out.ncx_path, ncx, err)) {
      xb::Document nd;
      if (xb::parse_xml(ncx, nd, xerr, l, c)) {
        if (!descendants(nd.document_element(), "navPoint").empty()) {
          out.obs.toc = true;
          out.obs.toc_source = "ncx";
        }
      } else {
        out.warnings.push_back("NCX " + out.ncx_path + " is not well-formed XML: " + xerr);
      }
    }
  }

  // ---- content documents (spine) ----
  std::set<std::string> seen;
  for (const auto& r : spine) {
    auto sit = byid.find(r.idref);
    if (sit == byid.end()) continue;
    const Item& it = items[sit->second];
    if (it.media_type != "application/xhtml+xml" && it.media_type != "text/html") continue;
    if (seen.count(it.path)) continue;
    seen.insert(it.path);
    out.obs.xhtml_docs++;
    std::string body;
    if (!zip.read(it.path, body, err)) {
      out.warnings.push_back("content document " + it.path + " could not be read: " + err);
      continue;
    }
    xb::Document d;
    if (!xb::parse_xml(body, d, xerr, l, c)) {
      out.warnings.push_back("content document " + it.path + " line " + std::to_string(l) + ": " + xerr);
      continue;
    }
    out.obs.xhtml_parsed++;
    scan_doc(d.document_element(), out.obs, true);
  }

  out.ok = true;
  return true;
}

}  // namespace bn
