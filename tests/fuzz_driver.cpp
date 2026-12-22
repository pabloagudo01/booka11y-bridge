// BookA11y Bridge in-process fuzz driver (ONIX XML, EPUB ZIP, XSD-result JSON, XML attack shapes).
// Deterministic (xorshift64* PRNG with a fixed seed). Every iteration calls the same audit core as the CLI/WASM.
// Build with -fsanitize=address,undefined for the sanitizer campaign (see tests/run_fuzz.py).
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "audit.hpp"
#include "common.hpp"
#include "epub.hpp"
#include "onix.hpp"
#include "xml.hpp"
#include "zip.hpp"

namespace {

struct Rng {
  uint64_t s;
  explicit Rng(uint64_t seed) : s(seed ? seed : 0x9E3779B97F4A7C15ULL) {}
  uint64_t next() {
    uint64_t x = s;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    s = x;
    return x * 0x2545F4914F6CDD1DULL;
  }
  size_t below(size_t n) { return n ? (size_t)(next() % n) : 0; }
};

std::string read_file(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  if (!f) { std::cerr << "cannot read " << p << "\n"; std::exit(2); }
  std::ostringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

const char* kDict[] = {
    "97", "00", "01", "02", "03", "04", "05", "06", "09", "10", "11", "12", "13", "14", "15", "16", "17", "18", "19", "20",
    "21", "22", "24", "25", "26", "27", "28", "29", "30", "32", "36", "37", "41", "53", "75", "76", "77", "80", "81", "82",
    "84", "85", "86", "90", "91", "98", "99", "<", ">", "&", "\"", "'", "/", "<!--", "-->", "<![CDATA[", "]]>", "\0",
    "\xFF\xFE", "\xC3\x28", "&#x0;", "&#x110000;", "&xxe;", "<!DOCTYPE", "<!ENTITY", "<a>", "</a>", "accessibility",
    "schema:accessibilityHazard", "dcterms:conformsTo", "EPUB Accessibility 1.1", "WCAG 2.2", "Level AA",
    "<productformfeature><b334>", "</productformfeature>", "<ProductFormFeature>", "</ProductFormFeature>",
    "ProductFormFeatureType", "ProductFormFeatureValue", "9783112239476", "9798238013428", "1234567890128",
};

std::string mutate(const std::string& in, Rng& rng, size_t max_size) {
  std::string s = in;
  int ops = 1 + (int)rng.below(6);
  for (int k = 0; k < ops; ++k) {
    if (s.size() > max_size) s.resize(max_size);
    int op = (int)rng.below(10);
    if (op == 0 && !s.empty()) {  // bit flip
      size_t p = rng.below(s.size());
      s[p] = (char)(s[p] ^ (1u << rng.below(8)));
    } else if (op == 1 && !s.empty()) {  // random byte replacement
      size_t p = rng.below(s.size());
      s[p] = (char)(rng.next() & 0xFF);
    } else if (op == 2 && !s.empty()) {  // truncate
      s.resize(rng.below(s.size() + 1));
    } else if (op == 3) {  // dictionary token overwrite
      size_t p = rng.below(s.size() + 1);
      const char* tok = kDict[rng.below(sizeof(kDict) / sizeof(kDict[0]))];
      size_t n = std::strlen(tok);
      if (n == 0) n = 1;
      s.replace(p, std::min(n, s.size() - std::min(p, s.size())), tok, n);
    } else if (op == 4 && !s.empty()) {  // delete a chunk
      size_t p = rng.below(s.size());
      size_t n = 1 + rng.below(std::min<size_t>(64, s.size() - p));
      s.erase(p, n);
    } else if (op == 5 && !s.empty()) {  // duplicate a chunk
      size_t p = rng.below(s.size());
      size_t n = 1 + rng.below(std::min<size_t>(128, s.size() - p));
      s.insert(p, s.substr(p, n));
    } else if (op == 6 && !s.empty()) {  // overwrite with repeated byte
      size_t p = rng.below(s.size());
      size_t n = 1 + rng.below(std::min<size_t>(256, s.size() - p));
      s.replace(p, n, n, (char)(rng.next() & 0xFF));
    } else if (op == 7 && !s.empty()) {  // swap halves / chunks
      size_t a = rng.below(s.size()), b = rng.below(s.size());
      std::swap(s[a], s[b]);
    } else if (op == 8 && !s.empty()) {  // insert random bytes
      size_t p = rng.below(s.size());
      size_t n = 1 + rng.below(32);
      std::string junk;
      junk.resize(n);
      for (size_t i = 0; i < n; ++i) junk[i] = (char)(rng.next() & 0xFF);
      s.insert(p, junk);
    } else if (op == 9 && s.size() > 16) {  // splice at a random point
      size_t a = rng.below(s.size()), b = rng.below(s.size());
      s = s.substr(0, a) + s.substr(b);
    }
  }
  if (s.size() > max_size) s.resize(max_size);
  return s;
}

std::string xml_attack(Rng& rng) {
  static const char* head_ref = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><ONIXMessage xmlns=\"http://ns.editeur.org/onix/3.0/reference\" release=\"3.0\"><Header><Sender><SenderName>X</SenderName></Sender></Header><Product><RecordReference>r</RecordReference><NotificationType>03</NotificationType><ProductIdentifier><ProductIDType>15</ProductIDType><IDValue>9798238013428</IDValue></ProductIdentifier><ProductForm>EB</ProductForm>";
  static const char* head_short = "<?xml version=\"1.0\"?><ONIXmessage xmlns=\"http://ns.editeur.org/onix/3.1/short\" release=\"3.1\"><Header><Sender><SenderName>X</SenderName></Sender></Header><Product><a001>r</a001><a002>03</a002><productidentifier><b221>15</b221><b244>9798238013428</b244></productidentifier><b012>EB</b012>";
  int kind = (int)rng.below(9);
  std::string head = (rng.below(2) ? head_ref : head_short);
  std::string body;
  switch (kind) {
    case 0: {  // billion laughs / entity expansion
      body = "<?xml version=\"1.0\"?><!DOCTYPE lolz [<!ENTITY lol \"lol\"><!ENTITY lol2 \"&lol;&lol;&lol;&lol;&lol;&lol;&lol;&lol;&lol;&lol;\"><!ENTITY lol3 \"&lol2;&lol2;&lol2;&lol2;&lol2;&lol2;&lol2;&lol2;&lol2;&lol2;\">]><ONIXMessage xmlns=\"http://ns.editeur.org/onix/3.0/reference\">&lol3;</ONIXMessage>";
      break;
    }
    case 1: {  // external entity (XXE)
      body = "<?xml version=\"1.0\"?><!DOCTYPE foo [<!ENTITY xxe SYSTEM \"file:///etc/passwd\">]><ONIXMessage xmlns=\"http://ns.editeur.org/onix/3.0/reference\"><Product><RecordReference>&xxe;</RecordReference></Product></ONIXMessage>";
      break;
    }
    case 2: {  // deep nesting
      size_t d = 200 + rng.below(3000);
      body = head + "<ProductFormFeature><ProductFormFeatureType>09</ProductFormFeatureType><ProductFormFeatureValue>14</ProductFormFeatureValue></ProductFormFeature>";
      for (size_t i = 0; i < d; ++i) body += "<x>";
      body += "deep";
      for (size_t i = 0; i < d; ++i) body += "</x>";
      body += "</Product></ONIXMessage>";
      break;
    }
    case 3: {  // pick a well-formed message and inject NUL / control bytes
      std::string s = head + "<ProductFormFeature><ProductFormFeatureType>09</ProductFormFeatureType><ProductFormFeatureValue>14</ProductFormFeatureValue></ProductFormFeature></Product></ONIXMessage>";
      size_t p = rng.below(s.size());
      for (size_t i = 0; i < 1 + rng.below(8); ++i) s.insert(p, 1, (char)(rng.below(32)));
      body = s;
      break;
    }
    case 4: {  // huge attribute / long name
      size_t n = 100 + rng.below(20000);
      body = head + "<ProductFormFeature " + std::string(n, 'A') + "=\"1\"><ProductFormFeatureType>09</ProductFormFeatureType><ProductFormFeatureValue>14</ProductFormFeatureValue></ProductFormFeature></Product></ONIXMessage>";
      break;
    }
    case 5: {  // mismatched closing tags / namespace confusion
      body = head + "<b334>11";  // short tag in reference message
      if (rng.below(2)) body += "</ProductFormFeature>";
      body += "</Product></ONIXMessage>";
      break;
    }
    case 6: {  // many sibling elements
      body = head;
      size_t n = 50 + rng.below(400);
      for (size_t i = 0; i < n; ++i) body += "<ProductFormFeature><ProductFormFeatureType>09</ProductFormFeatureType><ProductFormFeatureValue>" + std::to_string(rng.below(99)) + "</ProductFormFeatureValue><ProductFormFeatureDescription>" + std::string(rng.below(50), 's') + "</ProductFormFeatureDescription></ProductFormFeature>";
      body += "</Product></ONIXMessage>";
      break;
    }
    case 7: {  // invalid UTF-8 / surrogate code points
      body = head + "<ProductFormFeature><ProductFormFeatureType>09</ProductFormFeatureType><ProductFormFeatureValue>14</ProductFormFeatureValue><ProductFormFeatureDescription>";
      for (size_t i = 0; i < 20; ++i) body += (char)(0x80 + rng.below(0x80));
      body += "</ProductFormFeatureDescription></ProductFormFeature></Product></ONIXMessage>";
      break;
    }
    default: {  // random garbage
      size_t n = 16 + rng.below(4000);
      body.resize(n);
      for (size_t i = 0; i < n; ++i) body[i] = (char)(rng.next() & 0xFF);
      break;
    }
  }
  return body;
}

std::string xsd_json_mutate(const std::string& base, Rng& rng) {
  return mutate(base, rng, 1 << 20);
}

bool looks_like_report(const std::string& out) {
  return out.size() > 64 && out.find("\"schema\":\"booka11y-bridge/audit/1.0\"") != std::string::npos && out.back() == '}';
}

}  // namespace

int main(int argc, char** argv) {
  size_t iters = argc > 1 ? (size_t)std::strtoull(argv[1], nullptr, 10) : 12000;
  uint64_t seed = argc > 2 ? std::strtoull(argv[2], nullptr, 10) : 20261222ULL;
  std::string corpus = argc > 3 ? argv[3] : "corpus";
  std::string outjson = argc > 4 ? argv[4] : "";

  Rng rng(seed);
  std::vector<std::string> onix_seeds = {
      read_file(corpus + "/onix/official/Onix3sample_refnames.xml"),
      read_file(corpus + "/onix/official/Onix3sample_shorttags.xml"),
      read_file(corpus + "/onix/real/uplo_14715.xml"),
      read_file(corpus + "/onix/derived/clean_ref_30.xml"),
      read_file(corpus + "/onix/derived/overclaim_degruyter_style.xml"),
      read_file(corpus + "/onix/derived/clean_short_31.xml"),
  };
  std::vector<std::string> epub_seeds = {
      read_file(corpus + "/epub/real/1342.epub3.images.epub"),
      read_file(corpus + "/epub/real/pg_1260.epub"),
      read_file(corpus + "/epub/derived/clean.epub"),
      read_file(corpus + "/epub/derived/img_no_alt.epub"),
      read_file(corpus + "/epub/derived/bad_meta.epub"),
  };
  const std::string clean_onix = read_file(corpus + "/onix/derived/clean_ref_30.xml");
  const std::string clean_epub = read_file(corpus + "/epub/derived/clean.epub");
  const std::string xsd_base =
      "{\"items\":[{\"index\":0,\"status\":\"valid\",\"schema\":\"ONIX 3.0 BookProduct XSD (reference tags)\","
      "\"engine\":\"fuzz\",\"namespace\":\"http://ns.editeur.org/onix/3.0/reference\",\"errors\":[]}]}";
  bn::XsdSet valid_xsd;
  if (!bn::parse_xsd_set(xsd_base, valid_xsd)) { std::cerr << "base xsd json invalid\n"; return 2; }

  size_t cats[6] = {0, 0, 0, 0, 0, 0};
  size_t failures = 0, max_out = 0;
  double max_ms = 0, total_ms = 0, slowest_onix_ms = 0;
  uint64_t total_in = 0, total_out = 0;
  std::string first_failure;
  auto t_all = std::chrono::steady_clock::now();

  for (size_t i = 0; i < iters; ++i) {
    int cat = (int)(i % 7);
    std::string onix, epub, xsdj;
    const bn::XsdSet* xsd = &valid_xsd;
    bn::XsdSet tmp_xsd;
    bool use_xsd = true;
    switch (cat) {
      case 0:  // ONIX mutation, clean EPUB
        onix = mutate(onix_seeds[rng.below(onix_seeds.size())], rng, 2u << 20);
        epub = clean_epub;
        break;
      case 1:  // EPUB mutation, clean ONIX
        onix = clean_onix;
        epub = mutate(epub_seeds[rng.below(epub_seeds.size())], rng, 8u << 20);
        break;
      case 2:  // both mutated
        onix = mutate(onix_seeds[rng.below(onix_seeds.size())], rng, 2u << 20);
        epub = mutate(epub_seeds[rng.below(epub_seeds.size())], rng, 8u << 20);
        break;
      case 3:  // structured XML attack shapes
        onix = xml_attack(rng);
        epub = clean_epub;
        break;
      case 4:  // XSD-result JSON mutation with a valid pair
        onix = clean_onix;
        epub = clean_epub;
        xsdj = xsd_json_mutate(xsd_base, rng);
        if (bn::parse_xsd_set(xsdj, tmp_xsd)) xsd = &tmp_xsd;
        break;
      case 5:  // XML attack shapes + EPUB mutation together
        onix = xml_attack(rng);
        epub = mutate(epub_seeds[rng.below(epub_seeds.size())], rng, 4u << 20);
        break;
      default:  // truncations only
        onix = onix_seeds[rng.below(onix_seeds.size())];
        onix.resize(rng.below(onix.size() + 1));
        epub = epub_seeds[rng.below(epub_seeds.size())];
        epub.resize(rng.below(epub.size() + 1));
        break;
    }
    (void)use_xsd;
    cats[cat < 6 ? cat : 5]++;
    total_in += onix.size() + epub.size();
    auto t0 = std::chrono::steady_clock::now();
    std::string out;
    try {
      out = bn::audit_to_json(onix, epub, xsd);
    } catch (const std::exception& e) {
      out = std::string("EXCEPTION: ") + e.what();
    } catch (...) {
      out = "EXCEPTION: unknown";
    }
    auto t1 = std::chrono::steady_clock::now();
    double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    total_ms += ms;
    if (ms > max_ms) max_ms = ms;
    if (cat == 0 && ms > slowest_onix_ms) slowest_onix_ms = ms;
    total_out += out.size();
    if (out.size() > max_out) max_out = out.size();
    if (!looks_like_report(out)) {
      ++failures;
      if (first_failure.empty()) {
        first_failure = "cat=" + std::to_string(cat) + " in=" + std::to_string(onix.size() + epub.size()) + " out=" + out.substr(0, 200);
      }
    }
  }
  double wall_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t_all).count();
  std::ostringstream js;
  js << "{\n"
     << "  \"iterations\": " << iters << ",\n"
     << "  \"seed\": " << seed << ",\n"
     << "  \"categories\": {\"onix_mutation\": " << cats[0] << ", \"epub_mutation\": " << cats[1]
     << ", \"both_mutated\": " << cats[2] << ", \"xml_attack_shapes\": " << cats[3]
     << ", \"xsd_json_mutation\": " << cats[4] << ", \"mixed_and_truncation\": " << cats[5] << "},\n"
     << "  \"failures\": " << failures << ",\n"
     << "  \"first_failure\": \"" << first_failure.substr(0, 160) << "\",\n"
     << "  \"total_input_bytes\": " << total_in << ",\n"
     << "  \"total_output_bytes\": " << total_out << ",\n"
     << "  \"max_output_bytes\": " << max_out << ",\n"
     << "  \"wall_ms\": " << wall_ms << ",\n"
     << "  \"audit_ms_sum\": " << total_ms << ",\n"
     << "  \"mean_ms\": " << (iters ? total_ms / (double)iters : 0) << ",\n"
     << "  \"max_ms\": " << max_ms << ",\n"
     << "  \"max_onix_mutation_ms\": " << slowest_onix_ms << "\n"
     << "}\n";
  if (!outjson.empty()) {
    std::ofstream f(outjson);
    f << js.str();
  }
  std::cout << js.str();
  return failures == 0 ? 0 : 1;
}
