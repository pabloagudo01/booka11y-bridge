#include "xml.hpp"
#include <algorithm>
#include <cstring>

namespace xb {

void Node::append_string_value(std::string& out) const {
  if (type == Text || type == Attribute) {
    out += value;
    return;
  }
  for (const Node* c : children) c->append_string_value(out);
}

Node* Document::document_element() const {
  if (!root) return nullptr;
  for (Node* c : root->children)
    if (c->type == Node::Element) return c;
  return nullptr;
}

namespace {

constexpr size_t kMaxInput = 64u * 1024u * 1024u;
constexpr int kMaxDepth = 512;
constexpr size_t kMaxNodes = 4000000u;
constexpr size_t kMaxAttrsPerElement = 2048;

inline bool is_name_start(unsigned char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == ':' || c >= 0x80;
}
inline bool is_name_char(unsigned char c) {
  return is_name_start(c) || (c >= '0' && c <= '9') || c == '-' || c == '.';
}
inline bool is_ws(unsigned char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }

void append_utf8(std::string& out, uint32_t cp) {
  if (cp < 0x80) {
    out.push_back((char)cp);
  } else if (cp < 0x800) {
    out.push_back((char)(0xC0 | (cp >> 6)));
    out.push_back((char)(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out.push_back((char)(0xE0 | (cp >> 12)));
    out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back((char)(0x80 | (cp & 0x3F)));
  } else {
    out.push_back((char)(0xF0 | (cp >> 18)));
    out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back((char)(0x80 | (cp & 0x3F)));
  }
}

bool valid_xml_char(uint32_t cp) {
  return cp == 0x9 || cp == 0xA || cp == 0xD || (cp >= 0x20 && cp <= 0xD7FF) ||
         (cp >= 0xE000 && cp <= 0xFFFD) || (cp >= 0x10000 && cp <= 0x10FFFF);
}

struct NsEntry {
  std::string prefix;
  std::string uri;
};

struct PendingAttr {
  std::string name;
  std::string value;
  int line = 1, col = 1;
};

class Parser {
 public:
  Parser(const std::string& raw, Document& doc, bool allow_doctype) : doc_(doc), allow_doctype_(allow_doctype) {
    // Normalize line endings (XML 1.0 §2.11) and strip UTF-8 BOM.
    size_t i = 0;
    if (raw.size() >= 3 && (unsigned char)raw[0] == 0xEF && (unsigned char)raw[1] == 0xBB &&
        (unsigned char)raw[2] == 0xBF)
      i = 3;
    src_.reserve(raw.size());
    for (; i < raw.size(); ++i) {
      char c = raw[i];
      if (c == '\r') {
        src_.push_back('\n');
        if (i + 1 < raw.size() && raw[i + 1] == '\n') ++i;
      } else {
        src_.push_back(c);
      }
    }
    ns_.push_back({"xml", "http://www.w3.org/XML/1998/namespace"});
  }

  bool run(std::string& err, int& eline, int& ecol) {
    if (!parse_prolog() || !parse_root_and_epilog()) {
      err = err_;
      eline = err_line_;
      ecol = err_col_;
      return false;
    }
    return true;
  }

 private:
  std::string src_;
  Document& doc_;
  bool allow_doctype_ = true;
  size_t p_ = 0;
  int line_ = 1, col_ = 1;
  int order_ = 0;
  int depth_ = 0;
  std::vector<NsEntry> ns_;
  std::string err_;
  int err_line_ = 1, err_col_ = 1;

  bool eof() const { return p_ >= src_.size(); }
  unsigned char peek(size_t k = 0) const {
    return (p_ + k < src_.size()) ? (unsigned char)src_[p_ + k] : 0;
  }
  bool starts(const char* s) const {
    size_t n = std::strlen(s);
    return p_ + n <= src_.size() && src_.compare(p_, n, s) == 0;
  }
  unsigned char advance() {
    if (p_ >= src_.size()) return 0;
    unsigned char c = (unsigned char)src_[p_++];
    if (c == '\n') {
      ++line_;
      col_ = 1;
    } else if ((c & 0xC0) != 0x80) {
      ++col_;
    }
    return c;
  }
  void advance_n(size_t n) {
    for (size_t i = 0; i < n && !eof(); ++i) advance();
  }
  bool fail(const std::string& msg) {
    if (err_.empty()) {
      err_ = msg;
      err_line_ = line_;
      err_col_ = col_;
    }
    return false;
  }
  bool fail_at(const std::string& msg, int l, int c) {
    if (err_.empty()) {
      err_ = msg;
      err_line_ = l;
      err_col_ = c;
    }
    return false;
  }
  void skip_ws() {
    while (!eof() && is_ws(peek())) advance();
  }
  Node* new_node(Node::Type t, int l, int c) {
    if (doc_.pool.size() >= kMaxNodes) {
      fail("document exceeds node limit");
      return nullptr;
    }
    Node* n = doc_.alloc();
    n->type = t;
    n->line = l;
    n->col = c;
    n->order = order_++;
    return n;
  }

  bool read_qname(std::string& out) {
    int l = line_, c = col_;
    if (eof() || !is_name_start(peek()) || peek() == ':' || peek() == '-' || peek() == '.')
      return fail_at("expected XML name", l, c);
    out.clear();
    while (!eof() && is_name_char(peek())) out.push_back((char)advance());
    int colons = 0;
    for (size_t i = 0; i < out.size(); ++i) {
      if (out[i] == ':') {
        ++colons;
        if (i == 0 || i + 1 == out.size()) return fail_at("invalid qualified name '" + out + "'", l, c);
      }
    }
    if (colons > 1) return fail_at("invalid qualified name '" + out + "'", l, c);
    return true;
  }

  bool parse_reference(bool in_attr, std::string& out) {
    // At '&'
    int l = line_, c = col_;
    advance();
    std::string name;
    while (!eof() && peek() != ';') {
      unsigned char ch = peek();
      if (is_ws(ch) || ch == '&' || ch == '<' || name.size() > 16)
        return fail_at("malformed entity reference", l, c);
      name.push_back((char)advance());
    }
    if (eof()) return fail_at("unterminated entity reference", l, c);
    advance();  // ';'
    if (name.empty()) return fail_at("empty entity reference", l, c);
    if (name == "amp") { out.push_back('&'); return true; }
    if (name == "lt") { out.push_back('<'); return true; }
    if (name == "gt") { out.push_back('>'); return true; }
    if (name == "quot") { out.push_back('"'); return true; }
    if (name == "apos") { out.push_back('\''); return true; }
    if (name[0] == '#') {
      uint32_t cp = 0;
      bool hex = name.size() > 1 && (name[1] == 'x' || name[1] == 'X');
      size_t start = hex ? 2 : 1;
      if (start >= name.size()) return fail_at("invalid character reference &" + name + ";", l, c);
      for (size_t i = start; i < name.size(); ++i) {
        char d = name[i];
        uint32_t v;
        if (d >= '0' && d <= '9') v = (uint32_t)(d - '0');
        else if (hex && d >= 'a' && d <= 'f') v = (uint32_t)(d - 'a' + 10);
        else if (hex && d >= 'A' && d <= 'F') v = (uint32_t)(d - 'A' + 10);
        else return fail_at("invalid character reference &" + name + ";", l, c);
        if (cp > 0x10FFFF / 16) return fail_at("character reference out of range", l, c);
        cp = cp * (hex ? 16 : 10) + v;
      }
      if (!valid_xml_char(cp)) return fail_at("character reference to illegal XML character", l, c);
      append_utf8(out, cp);
      return true;
    }
    (void)in_attr;
    return fail_at("undefined entity &" + name + "; (DTD entities are not supported)", l, c);
  }

  bool parse_attr_value(std::string& out) {
    if (eof() || (peek() != '"' && peek() != '\'')) return fail("expected quoted attribute value");
    unsigned char q = advance();
    while (!eof()) {
      unsigned char ch = peek();
      if (ch == q) {
        advance();
        return true;
      }
      if (ch == '<') return fail("'<' is not allowed in attribute values");
      if (ch == '&') {
        if (!parse_reference(true, out)) return false;
      } else if (ch == '\t' || ch == '\n') {
        advance();
        out.push_back(' ');  // XML attribute-value normalization
      } else {
        if (ch < 0x20) return fail("illegal control character in attribute value");
        out.push_back((char)advance());
      }
    }
    return fail("unterminated attribute value");
  }

  bool skip_comment() {
    int l = line_, c = col_;
    advance_n(4);  // <!--
    while (!eof()) {
      if (starts("-->")) {
        advance_n(3);
        return true;
      }
      if (starts("--")) return fail_at("'--' is not allowed inside a comment", line_, col_);
      if (peek() < 0x20 && peek() != '\n' && peek() != '\t') return fail("illegal control character in comment");
      advance();
    }
    return fail_at("unterminated comment", l, c);
  }

  bool skip_pi() {
    int l = line_, c = col_;
    advance_n(2);  // <?
    while (!eof()) {
      if (starts("?>")) {
        advance_n(2);
        return true;
      }
      advance();
    }
    return fail_at("unterminated processing instruction", l, c);
  }

  bool skip_doctype() {
    int l = line_, c = col_;
    advance_n(9);  // <!DOCTYPE
    int bracket = 0;
    unsigned char quote = 0;
    while (!eof()) {
      unsigned char ch = peek();
      if (quote) {
        advance();
        if (ch == quote) quote = 0;
        continue;
      }
      if (ch == '"' || ch == '\'') {
        quote = ch;
        advance();
      } else if (ch == '[') {
        ++bracket;
        advance();
      } else if (ch == ']') {
        if (bracket == 0) return fail("unexpected ']' in DOCTYPE");
        --bracket;
        advance();
      } else if (ch == '>' && bracket == 0) {
        advance();
        return true;
      } else {
        if (ch == '<' && bracket == 0) return fail("unexpected '<' in DOCTYPE");
        advance();
      }
    }
    return fail_at("unterminated DOCTYPE", l, c);
  }

  std::string resolve_prefix(const std::string& prefix, bool is_attr, bool& ok) {
    ok = true;
    if (is_attr && prefix.empty()) return "";
    for (size_t i = ns_.size(); i-- > 0;) {
      if (ns_[i].prefix == prefix) return ns_[i].uri;
    }
    if (prefix.empty()) return "";  // no default namespace
    ok = false;
    return "";
  }

  bool parse_prolog() {
    if (eof()) return fail("empty document");
    for (;;) {
      skip_ws();
      if (eof()) return fail("document has no root element");
      if (starts("<?")) {
        if (!skip_pi()) return false;
      } else if (starts("<!--")) {
        if (!skip_comment()) return false;
      } else if (starts("<!DOCTYPE")) {
        // XHTML content documents legitimately carry <!DOCTYPE html>; it is skipped, never fetched or expanded.
        // ONIX messages run with allow_doctype=false and reject DOCTYPE outright.
        if (!allow_doctype_) return fail("DOCTYPE declarations are not accepted");
        if (!skip_doctype()) return false;
      } else if (peek() == '<') {
        return true;
      } else {
        return fail("unexpected character data before root element");
      }
    }
  }

  bool parse_root_and_epilog() {
    if (depth_ > 0) return fail("internal depth error");
    int l = line_, c = col_;
    Node* root = new_node(Node::Document, l, c);
    if (!root) return false;
    doc_.root = root;
    if (!parse_element(root)) return false;
    for (;;) {
      skip_ws();
      if (eof()) return true;
      if (starts("<?")) {
        if (!skip_pi()) return false;
      } else if (starts("<!--")) {
        if (!skip_comment()) return false;
      } else {
        return fail("content after root element is not allowed");
      }
    }
  }

  bool parse_element(Node* parent) {
    int l = line_, c = col_;
    if (depth_ >= kMaxDepth) return fail("element nesting exceeds limit");
    if (peek() != '<') return fail("expected '<'");
    advance();
    if (eof() || peek() == '/' || peek() == '!' || peek() == '?') return fail("invalid start tag");
    std::string qname;
    if (!read_qname(qname)) return false;
    Node* node = new_node(Node::Element, l, c);
    if (!node) return false;
    node->name = qname;
    node->parent = parent;
    node->depth = depth_;
    parent->children.push_back(node);
    ++depth_;

    std::vector<PendingAttr> pending;
    bool self_closing = false;
    for (;;) {
      size_t before_ws = p_;
      skip_ws();
      if (eof()) return fail_at("unterminated start tag <" + qname + ">", l, c);
      if (starts("/>")) {
        advance_n(2);
        self_closing = true;
        break;
      }
      if (peek() == '>') {
        advance();
        break;
      }
      if (p_ == before_ws) return fail("expected whitespace before attribute");
      if (pending.size() >= kMaxAttrsPerElement) return fail("too many attributes on element");
      int al = line_, ac = col_;
      std::string aname;
      if (!read_qname(aname)) return false;
      skip_ws();
      if (eof() || peek() != '=') return fail("expected '=' after attribute name '" + aname + "'");
      advance();
      skip_ws();
      PendingAttr pa;
      pa.name = aname;
      pa.line = al;
      pa.col = ac;
      if (!parse_attr_value(pa.value)) return false;
      for (const auto& prev : pending)
        if (prev.name == pa.name) return fail_at("duplicate attribute '" + aname + "'", al, ac);
      pending.push_back(std::move(pa));
    }

    // Namespace declarations.
    size_t ns_mark = ns_.size();
    for (const auto& pa : pending) {
      if (pa.name == "xmlns") {
        if (pa.value == "http://www.w3.org/XML/1998/namespace" ||
            pa.value == "http://www.w3.org/2000/xmlns/")
          return fail_at("illegal default namespace binding", pa.line, pa.col);
        ns_.push_back({"", pa.value});
      } else if (pa.name.rfind("xmlns:", 0) == 0) {
        std::string pf = pa.name.substr(6);
        if (pf.empty() || pa.value.empty()) return fail_at("illegal namespace declaration", pa.line, pa.col);
        if (pf == "xmlns") return fail_at("prefix 'xmlns' cannot be declared", pa.line, pa.col);
        if (pf == "xml" && pa.value != "http://www.w3.org/XML/1998/namespace")
          return fail_at("prefix 'xml' bound to wrong namespace", pa.line, pa.col);
        if (pf != "xml" && pa.value == "http://www.w3.org/XML/1998/namespace")
          return fail_at("only prefix 'xml' may bind the XML namespace", pa.line, pa.col);
        if (pa.value == "http://www.w3.org/2000/xmlns/")
          return fail_at("prefix cannot bind the xmlns namespace", pa.line, pa.col);
        ns_.push_back({pf, pa.value});
      }
    }

    // Resolve element name.
    {
      size_t colon = qname.find(':');
      bool ok = true;
      if (colon != std::string::npos) {
        node->prefix = qname.substr(0, colon);
        node->local = qname.substr(colon + 1);
        node->uri = resolve_prefix(node->prefix, false, ok);
      } else {
        node->prefix.clear();
        node->local = qname;
        node->uri = resolve_prefix("", false, ok);
      }
      if (!ok) return fail_at("unbound namespace prefix '" + node->prefix + "' on element <" + qname + ">", l, c);
    }

    // Attributes (namespace declarations are not attributes in the data model).
    for (const auto& pa : pending) {
      if (pa.name == "xmlns" || pa.name.rfind("xmlns:", 0) == 0) continue;
      Node* attr = new_node(Node::Attribute, pa.line, pa.col);
      if (!attr) return false;
      attr->name = pa.name;
      attr->value = pa.value;
      attr->parent = node;
      size_t colon = pa.name.find(':');
      bool ok = true;
      if (colon != std::string::npos) {
        attr->prefix = pa.name.substr(0, colon);
        attr->local = pa.name.substr(colon + 1);
        attr->uri = resolve_prefix(attr->prefix, true, ok);
      } else {
        attr->prefix.clear();
        attr->local = pa.name;
        attr->uri.clear();
      }
      if (!ok) return fail_at("unbound namespace prefix '" + attr->prefix + "' on attribute '" + pa.name + "'", pa.line, pa.col);
      for (Node* prev : node->attrs)
        if (prev->local == attr->local && prev->uri == attr->uri)
          return fail_at("duplicate expanded attribute name '" + pa.name + "'", pa.line, pa.col);
      node->attrs.push_back(attr);
    }

    if (self_closing) {
      ns_.resize(ns_mark);
      --depth_;
      return true;
    }

    // Content.
    for (;;) {
      if (eof()) return fail_at("unexpected end of input: element <" + qname + "> opened at line " +
                                    std::to_string(l) + " is not closed", l, c);
      if (peek() == '<') {
        if (starts("</")) {
          int el = line_, ec = col_;
          advance_n(2);
          std::string ename;
          if (!read_qname(ename)) return false;
          skip_ws();
          if (eof() || peek() != '>') return fail_at("malformed closing tag </" + ename + ">", el, ec);
          advance();
          if (ename != qname)
            return fail_at("mismatched closing tag </" + ename + ">, expected </" + qname + ">", el, ec);
          ns_.resize(ns_mark);
          --depth_;
          return true;
        } else if (starts("<!--")) {
          if (!skip_comment()) return false;
        } else if (starts("<![CDATA[")) {
          int cl = line_, cc = col_;
          advance_n(9);
          std::string text;
          bool closed = false;
          while (!eof()) {
            if (starts("]]>")) {
              advance_n(3);
              closed = true;
              break;
            }
            if (peek() < 0x20 && peek() != '\n' && peek() != '\t') return fail("illegal control character in CDATA");
            text.push_back((char)advance());
          }
          if (!closed) return fail_at("unterminated CDATA section", cl, cc);
          if (!text.empty()) {
            if (!node->children.empty() && node->children.back()->type == Node::Text) {
              node->children.back()->value += text;
            } else {
              Node* tn = new_node(Node::Text, cl, cc);
              if (!tn) return false;
              tn->value = std::move(text);
              tn->parent = node;
              node->children.push_back(tn);
            }
          }
        } else if (starts("<?")) {
          if (!skip_pi()) return false;
        } else if (starts("<!")) {
          return fail("unexpected markup declaration in content");
        } else {
          if (!parse_element(node)) return false;
        }
      } else {
        int tl = line_, tc = col_;
        std::string text;
        while (!eof() && peek() != '<') {
          unsigned char ch = peek();
          if (ch == '&') {
            if (!parse_reference(false, text)) return false;
          } else {
            if (ch < 0x20 && ch != '\n' && ch != '\t') return fail("illegal control character in text");
            if (ch == ']' && starts("]]>")) return fail("']]>' is not allowed in character data");
            text.push_back((char)advance());
          }
        }
        if (!text.empty()) {
          if (!node->children.empty() && node->children.back()->type == Node::Text) {
            node->children.back()->value += text;
          } else {
            Node* tn = new_node(Node::Text, tl, tc);
            if (!tn) return false;
            tn->value = std::move(text);
            tn->parent = node;
            node->children.push_back(tn);
          }
        }
      }
    }
  }
};

}  // namespace

bool parse_xml(const std::string& src, Document& doc, std::string& err, int& line, int& col, bool allow_doctype) {
  doc.clear();
  if (src.size() > kMaxInput) {
    err = "input exceeds 64 MB limit";
    line = 1;
    col = 1;
    return false;
  }
  // Strict UTF-8 validation (XML 1.0 well-formedness for UTF-8 entities).
  {
    size_t i = 0;
    int ln = 1, cl = 1;
    while (i < src.size()) {
      unsigned char c = (unsigned char)src[i];
      if (c < 0x80) {
        if (c == '\n') { ++ln; cl = 1; } else { ++cl; }
        ++i;
        continue;
      }
      size_t n = 0;
      unsigned int cp = 0, min = 0;
      if ((c >> 5) == 6) { n = 2; cp = c & 0x1f; min = 0x80; }
      else if ((c >> 4) == 14) { n = 3; cp = c & 0x0f; min = 0x800; }
      else if ((c >> 3) == 30) { n = 4; cp = c & 0x07; min = 0x10000; }
      bool okseq = n > 0 && i + n <= src.size();
      if (okseq) {
        for (size_t k = 1; k < n; ++k) {
          unsigned char d = (unsigned char)src[i + k];
          if ((d >> 6) != 2) { okseq = false; break; }
          cp = (cp << 6) | (d & 0x3f);
        }
        if (okseq && (cp < min || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff))) okseq = false;
      }
      if (!okseq) {
        err = "invalid UTF-8 byte sequence";
        line = ln; col = cl;
        return false;
      }
      i += n;
      ++cl;
    }
  }
  Parser p(src, doc, allow_doctype);
  bool ok = p.run(err, line, col);
  if (!ok) doc.clear();
  return ok;
}

}  // namespace xb
