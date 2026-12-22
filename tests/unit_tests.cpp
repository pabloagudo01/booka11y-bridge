// Unit tests for BookA11y Bridge engine internals (ISBN, XML hardening, ZIP/EPUB, ONIX codes, XSD-set parsing).
// Build & run: tests/run_unit.sh  (links the same C++17 sources as the CLI/WASM engine, no libxml2 needed).
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "audit.hpp"
#include "common.hpp"
#include "epub.hpp"
#include "onix.hpp"
#include "xml.hpp"
#include "zip.hpp"

using namespace bn;

static int g_pass = 0, g_fail = 0;
#define CHECK(cond) do { if (cond) { ++g_pass; } else { ++g_fail; std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " << #cond << "\n"; } } while (0)
#define CHECK_EQ(a, b) do { auto _a = (a); auto _b = (b); if (_a == _b) { ++g_pass; } else { ++g_fail; std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " << #a << " == " << #b << "  (got '" << _a << "' vs '" << _b << "')\n"; } } while (0)

static std::string slurp(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  std::ostringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

static bool has(const std::string& s, const std::string& sub) { return s.find(sub) != std::string::npos; }

int main(int argc, char** argv) {
  std::string corpus = argc > 1 ? argv[1] : "corpus";

  // ------------------------------------------------ ISBN normalisation + check digit
  CHECK_EQ(normalize_isbn("978-0-306-40615-7"), std::string("9780306406157"));
  CHECK_EQ(normalize_isbn("0-306-40615-2"), std::string("9780306406157"));
  CHECK_EQ(normalize_isbn("9780306406157"), std::string("9780306406157"));
  CHECK_EQ(normalize_isbn("ISBN 979-8-23801-342-8"), std::string("9798238013428"));
  CHECK_EQ(normalize_isbn("9798238013428"), std::string("9798238013428"));
  CHECK_EQ(normalize_isbn("0-8044-2957-X"), std::string("9780804429573"));
  CHECK_EQ(normalize_isbn("080442957x"), std::string("9780804429573"));
  CHECK_EQ(normalize_isbn("9780306406158"), std::string(""));   // wrong ISBN-13 check digit
  CHECK_EQ(normalize_isbn("0306406153"), std::string(""));       // wrong ISBN-10 check digit
  CHECK_EQ(normalize_isbn("0804429570"), std::string(""));       // X expected
  CHECK_EQ(normalize_isbn("9770306406157"), std::string(""));    // 977 is not an ISBN prefix
  CHECK_EQ(normalize_isbn(""), std::string(""));
  CHECK_EQ(normalize_isbn("12345"), std::string(""));
  CHECK_EQ(normalize_isbn("97803064061570"), std::string(""));   // 14 digits
  CHECK_EQ(norm_title("  Pride & Prejudice! "), std::string("prideprejudice"));

  // ------------------------------------------------ XML parser hardening
  {
    xb::Document d;
    std::string err;
    int line = 0, col = 0;
    CHECK(xb::parse_xml("<a xmlns='urn:x'><b k='1'>hi &amp; bye</b></a>", d, err, line, col));
    xb::Node* root = d.document_element();
    CHECK(root != nullptr);
    CHECK_EQ(root->local, std::string("a"));
    CHECK(root->uri == "urn:x");
    CHECK(root->children.size() == 1 && root->children[0]->local == "b");
    CHECK(root->children[0]->children.size() == 1 && root->children[0]->children[0]->value == "hi & bye");
    CHECK(root->children[0]->attrs.size() == 1 && root->children[0]->attrs[0]->name == "k" && root->children[0]->attrs[0]->value == "1");
    CHECK_EQ(root->children[0]->line, 1);
  }
  auto rejects = [&](const std::string& xml, const char* why) {
    xb::Document d;
    std::string err;
    int line = 0, col = 0;
    bool ok = xb::parse_xml(xml, d, err, line, col);
    if (ok) { ++g_fail; std::cerr << "FAIL parser accepted: " << why << "\n"; }
    else ++g_pass;
    return err;
  };
  {
    // Default (EPUB XHTML): <!DOCTYPE html> and external identifiers are skipped, never fetched or expanded.
    { xb::Document dd; std::string de; int dl = 0, dc = 0;
      CHECK(xb::parse_xml("<!DOCTYPE html><a/>", dd, de, dl, dc));
      CHECK(xb::parse_xml("<!DOCTYPE a SYSTEM 'http://127.0.0.1/x.dtd'><a><b/></a>", dd, de, dl, dc)); }
    // Entity references are never expanded (internal or external).
    std::string e = rejects("<!DOCTYPE x [<!ENTITY e 'boom'>]><a>&e;</a>", "internal entity reference");
    CHECK(has(e, "entity") || has(e, "Entity") || has(e, "unknown"));
    rejects("<?xml version='1.0'?><!DOCTYPE foo [<!ENTITY xxe SYSTEM 'file:///etc/passwd'>]><a>&xxe;</a>", "XXE external entity");
    // Strict ONIX mode: any DOCTYPE is rejected outright.
    {
      xb::Document sd; std::string se; int sl = 0, sc = 0;
      CHECK(!xb::parse_xml("<!DOCTYPE html><a/>", sd, se, sl, sc, false));
      CHECK(has(se, "DOCTYPE"));
    }
    rejects("<a>unterminated", "unterminated element");
    rejects("<a><b></a></b>", "mismatched tags");
    rejects("<a x='1' x='2'/>", "duplicate attribute");
    rejects("<a>\x00</a>", "NUL byte");
    rejects("<a>\xC3\x28</a>", "invalid UTF-8");
    rejects("", "empty input");
    rejects("   \n\t ", "whitespace input");
  }
  {
    // Plain long text is legal XML.
    xb::Document d;
    std::string err;
    int line = 0, col = 0;
    CHECK(xb::parse_xml("<a>" + std::string(700, 'x') + "</a>", d, err, line, col));
    // Deep nesting: 512 is the limit; 600 must be rejected without stack overflow.
    std::string deep;
    for (int i = 0; i < 600; ++i) deep += "<x>";
    deep += "v";
    for (int i = 0; i < 600; ++i) deep += "</x>";
    std::string e = rejects(deep, "deep nesting > 512");
    CHECK(has(e, "nesting"));
    // 64 MB input guard.
    std::string huge(64u * 1024u * 1024u + 16, ' ');
    std::string e2 = rejects(huge, ">64 MB input");
    CHECK(has(e2, "64 MB"));
    // XML declaration + BOM + CRLF normalisation.
    CHECK(xb::parse_xml("\xEF\xBB\xBF<?xml version=\"1.0\"?>\r\n<a>l1\r\nl2</a>", d, err, line, col));
    xb::Node* r2 = d.document_element();
    CHECK(r2 && r2->children.size() == 1 && r2->children[0]->value == "l1\nl2");
  }

  // ------------------------------------------------ ONIX code lists
  CHECK(is_valid_list196("00"));
  CHECK(is_valid_list196("02"));
  CHECK(is_valid_list196("14"));
  CHECK(is_valid_list196("97"));
  CHECK(!is_valid_list196("42"));
  CHECK(!is_valid_list196("100"));
  CHECK(!is_valid_list196("1"));
  CHECK(!is_valid_list196(""));
  CHECK(is_observable_feature("14"));
  CHECK(!is_observable_feature("15"));
  CHECK(is_a11y_hazard_code("00"));
  CHECK(is_a11y_hazard_code("13"));
  CHECK(is_a11y_hazard_code("24"));
  CHECK(!is_a11y_hazard_code("01"));   // physical-product warning, not an accessibility hazard
  CHECK(!is_a11y_hazard_code("99"));
  CHECK(has(list196_label("14"), "alternative"));
  CHECK(has(hazard_label("13"), "Flashing"));
  CHECK_EQ(hazard_label("99"), std::string("Unknown hazard code"));

  // ------------------------------------------------ EPUB conformance vocabulary (Ace 1.4.6)
  {
    EpubConforms c;
    CHECK(parse_epub_conforms("EPUB Accessibility 1.1 - WCAG 2.2 Level AA", c));
    CHECK(c.recognized && c.spec == "1.1" && c.wcag == "2.2" && c.level == "AA");
    CHECK(parse_epub_conforms("  epub accessibility 1.1 - wcag 2.0 level aaa ", c));
    CHECK(c.spec == "1.1" && c.wcag == "2.0" && c.level == "AAA");
    CHECK(parse_epub_conforms("http://www.idpf.org/epub/a11y/accessibility-20170105.html#wcag-aa", c));
    CHECK(c.spec == "1.0" && c.wcag == "2.0" && c.level == "AA");
    CHECK(!parse_epub_conforms("EPUB Accessibility 2.0 - WCAG 3.0 Level A", c));
    CHECK(!c.recognized);
  }

  // ------------------------------------------------ ONIX parsing
  {
    OnixParse p;
    std::string xml = slurp(corpus + "/onix/derived/clean_ref_30.xml");
    CHECK(parse_onix(xml, p));
    CHECK(p.release == "3.0");
    CHECK(p.format == "reference");
    CHECK(p.products.size() == 1);
    CHECK(p.products[0].isbns.size() == 1 && p.products[0].isbns[0] == "9798238013428");
    CHECK(!p.products[0].hazards.empty() && p.products[0].hazards[0] == "00");
    OnixParse p2;
    CHECK(parse_onix(slurp(corpus + "/onix/derived/clean_short_31.xml"), p2));
    CHECK(p2.release == "3.1");
    CHECK(p2.format == "short");
    CHECK(p2.products.size() == 1 && p2.products[0].a11y_codes.size() >= 5);
    OnixParse bad;
    CHECK(!parse_onix(slurp(corpus + "/onix/invalid/xxe_attempt.xml"), bad));
    CHECK(!bad.error.empty());
    CHECK(!parse_onix("", bad));
  }

  // ------------------------------------------------ XSD result JSON bridge + audit finalisation
  {
    XsdSet xs;
    CHECK(parse_xsd_set("", xs));
    CHECK(xs.items.empty());
    CHECK(parse_xsd_set("{\"items\":[{\"index\":0,\"status\":\"valid\",\"schema\":\"s\",\"engine\":\"e\",\"namespace\":\"n\",\"errors\":[]}]}", xs));
    CHECK(xs.items.size() == 1 && xs.items[0].status == "valid" && xs.items[0].engine == "e");
    CHECK(parse_xsd_set("{\"items\":[{\"index\":0,\"status\":\"invalid\",\"errors\":[{\"line\":27,\"code\":\"XSD_INVALID\",\"message\":\"bad\"}]}]}", xs));
    CHECK(xs.items.size() == 1 && xs.items[0].errors.size() == 1 && xs.items[0].errors[0].line == 27);
    CHECK(!parse_xsd_set("{not json", xs));
    CHECK(!xs.parse_error.empty());
    CHECK(!parse_xsd_set("{\"nope\":[]}", xs));
    // Host status is untrusted: unknown statuses normalise to not_run, and "valid" with diagnostics is invalid.
    CHECK(parse_xsd_set("{\"items\":[{\"index\":0,\"status\":\"banana\",\"errors\":[]}]}", xs));
    CHECK(xs.items.size() == 1 && xs.items[0].status == "not_run");
    CHECK(parse_xsd_set("{\"items\":[{\"index\":0,\"status\":\"valid\",\"errors\":[{\"line\":1,\"code\":\"XSD_INVALID\",\"message\":\"contradiction\"}]}]}", xs));
    CHECK(xs.items.size() == 1 && xs.items[0].status == "invalid");
  }

  // ------------------------------------------------ EPUB analysis + ZIP guards
  {
    std::string clean = slurp(corpus + "/epub/derived/clean.epub");
    CHECK(!clean.empty());
    EpubParse ep;
    CHECK(analyze_epub(clean, ep));
    CHECK(ep.package_version == "3.0" || ep.package_version == "3.3");
    CHECK(ep.isbns.size() == 1 && ep.isbns[0] == "9798238013428");
    CHECK(ep.obs.toc && ep.obs.xhtml_parsed == ep.obs.xhtml_docs && ep.obs.images_missing_alt == 0);
    CHECK(!ep.has_media_overlays);
    EpubParse bad;
    CHECK(!analyze_epub("", bad));
    CHECK(!analyze_epub("not a zip at all, definitely not", bad));
    CHECK(!bad.error.empty());
    CHECK(!analyze_epub(clean.substr(0, clean.size() / 2), bad));           // truncation
    CHECK(!analyze_epub(clean.substr(0, 21), bad));                         // < 22 bytes
    { EpubParse tg; (void)analyze_epub(clean + "trailing garbage", tg); ++g_pass; }  // must not crash
    // Byte-flip sweep: every mutation must either fail cleanly or parse, never crash.
    for (size_t i = 0; i < clean.size(); i += 997) {
      std::string m = clean;
      m[i] = (char)(m[i] ^ 0x5A);
      EpubParse tmp;
      (void)analyze_epub(m, tmp);
      ++g_pass;
    }
    // ZIP entry read limits: ask for an entry with an absurdly small max_size.
    bn::ZipArchive z;
    std::string err;
    CHECK(z.open(clean, err));
    CHECK(z.has("META-INF/container.xml"));
    std::string out;
    CHECK(!z.read("META-INF/container.xml", out, err, 4));
    CHECK(has(err, "size limit"));
    CHECK(!z.read("does/not/exist", out, err));
    CHECK(!z.open(clean, err));  // already open
    CHECK(z.entries().size() < 4096);
  }

  // ------------------------------------------------ audit report determinism + verdicts
  {
    std::string onix = slurp(corpus + "/onix/derived/clean_ref_30.xml");
    std::string epub = slurp(corpus + "/epub/derived/clean.epub");
    XsdSet valid;
    parse_xsd_set("{\"items\":[{\"index\":0,\"status\":\"valid\",\"schema\":\"ONIX 3.0\",\"engine\":\"unit\",\"namespace\":\"http://ns.editeur.org/onix/3.0/reference\",\"errors\":[]}]}", valid);
    std::string a = audit_to_json(onix, epub, &valid);
    std::string b = audit_to_json(onix, epub, &valid);
    CHECK(a == b);
    CHECK(has(a, "\"schema\":\"booka11y-bridge/audit/1.0\""));
    CHECK(has(a, "\"verdict\":\"CLEAR\""));
    CHECK(has(a, "\"score\":100"));
    // Invalid XSD result from host -> ONIX_XSD_INVALID error and BLOCK.
    XsdSet badx;
    parse_xsd_set("{\"items\":[{\"index\":0,\"status\":\"invalid\",\"schema\":\"ONIX 3.0\",\"engine\":\"unit\",\"namespace\":\"http://ns.editeur.org/onix/3.0/reference\",\"errors\":[{\"line\":27,\"code\":\"XSD_INVALID\",\"message\":\"Element 'BogusElement': This element is not expected.\"}]}]}", badx);
    std::string c = audit_to_json(onix, epub, &badx);
    CHECK(has(c, "ONIX_XSD_INVALID"));
    CHECK(has(c, "\"verdict\":\"BLOCK\""));
    // Missing XSD result (no host validation) -> REVIEW-level skip, never a silent pass.
    XsdSet empty;
    std::string d = audit_to_json(onix, epub, &empty);
    CHECK(has(d, "ONIX_XSD_NOT_RUN"));
    CHECK(d.find("ONIX_XSD_NOT_RUN") == d.rfind("ONIX_XSD_NOT_RUN"));  // exactly one issue, no duplicate
    // Byte-identical determinism must hold for a BLOCK case as well.
    std::string over = slurp(corpus + "/onix/derived/overclaim_degruyter_style.xml");
    std::string e1 = audit_to_json(over, slurp(corpus + "/epub/real/1342.epub3.images.epub"), &valid);
    std::string e2 = audit_to_json(over, slurp(corpus + "/epub/real/1342.epub3.images.epub"), &valid);
    CHECK(e1 == e2);
    CHECK(has(e1, "\"verdict\":\"BLOCK\""));
    CHECK(has(e1, "CROSS_CLAIM_UNSUPPORTED"));
    // Degenerate inputs: empty ONIX / empty EPUB must yield a JSON report with errors, not a crash.
    std::string z1 = audit_to_json("", epub, &valid);
    CHECK(has(z1, "\"schema\":\"booka11y-bridge/audit/1.0\""));
    CHECK(has(z1, "ONIX_XML_PARSE"));
    std::string z2 = audit_to_json(onix, "", &valid);
    CHECK(has(z2, "\"schema\":\"booka11y-bridge/audit/1.0\""));
    CHECK(has(z2, "\"verdict\":\"BLOCK\""));
  }

  std::cout << "unit tests: " << g_pass << " passed, " << g_fail << " failed\n";
  return g_fail == 0 ? 0 : 1;
}
