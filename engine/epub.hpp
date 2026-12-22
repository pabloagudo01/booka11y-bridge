// EPUB 3 package + content observation for accessibility cross-audits.
#pragma once
#include <string>
#include <vector>

namespace bn {

struct EpubMeta {
  std::string property;  // as written, e.g. schema:accessMode
  std::string value;
  std::string refines;
  std::string scheme;
  std::string id;
};

struct EpubConforms {
  std::string raw;
  bool recognized = false;
  std::string spec;     // "1.0" | "1.1"
  std::string wcag;     // "2.0" | "2.1" | "2.2"
  std::string level;    // "A" | "AA" | "AAA"
};

struct EpubObserved {
  bool toc = false;
  std::string toc_source;  // nav | ncx | ""
  bool landmarks = false;
  bool page_list = false;
  int page_list_links = 0;
  int pagebreaks = 0;
  int headings = 0;
  int heading_max_depth = 0;
  int xhtml_docs = 0;
  int xhtml_parsed = 0;
  int docs_with_lang = 0;
  int images_total = 0;
  int images_with_alt = 0;
  int images_missing_alt = 0;
  int images_decorative = 0;
  int mathml = 0;
  int svg = 0;
  int aria_attrs = 0;
  int elements_with_role = 0;
  int tables = 0;
  int tables_with_th = 0;
  int scripts = 0;
  int audio_elements = 0;
  int video_elements = 0;
  int smil_overlays = 0;
  bool fixed_layout = false;
  bool viewport_blocks_zoom = false;
  bool all_spine_resolved = false;
  int spine_missing = 0;
};

struct EpubParse {
  bool zip_ok = false;
  bool ok = false;  // package document parsed
  std::string error;
  std::string package_version;
  std::string unique_identifier;
  std::string opf_path;
  std::string opf_dir;
  std::string title;
  std::string modified;
  std::vector<std::string> identifiers;
  std::vector<std::string> isbns_raw;
  std::vector<std::string> isbns;
  std::vector<std::string> languages;
  std::vector<std::string> creators;
  std::vector<EpubMeta> metas;  // all <meta> elements in metadata
  // convenience views (document order)
  std::vector<std::string> access_mode, access_mode_sufficient, accessibility_feature, accessibility_hazard,
      accessibility_summary, accessibility_api, accessibility_control, conforms_to_raw;
  bool has_certified_by = false, has_certifier_credential = false, has_certifier_report = false;
  std::vector<std::string> exemptions;
  std::vector<EpubConforms> conforms;
  // manifest / structure
  int manifest_count = 0, spine_count = 0, images = 0, audio = 0, video = 0, smil = 0, xhtml_items = 0, scripted_items = 0;
  bool has_media_overlays = false;
  bool has_nav_item = false;
  bool has_ncx = false;
  std::string nav_path, ncx_path;
  EpubObserved obs;
  std::vector<std::string> warnings;  // parse warnings (non-fatal)
};

bool analyze_epub(const std::string& zip_bytes, EpubParse& out);
bool parse_epub_conforms(const std::string& raw, EpubConforms& out);

}  // namespace bn
