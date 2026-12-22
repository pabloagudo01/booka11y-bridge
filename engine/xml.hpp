// XML DOM + strict, self-contained parser (no external entities, no DTD expansion).
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace xb {

struct Node {
  enum Type { Document, Element, Text, Attribute } type = Document;
  Node* parent = nullptr;
  std::vector<Node*> children;  // Document/Element: element + text nodes in order
  std::vector<Node*> attrs;     // Element: attribute nodes
  std::string name;             // qualified name as written (local for default-ns element)
  std::string prefix;
  std::string local;
  std::string uri;
  std::string value;            // Text/Attribute value
  int line = 1, col = 1;        // 1-based position of the node start
  int order = 0;                // document order
  int depth = 0;

  bool is_element() const { return type == Element; }
  bool is_text() const { return type == Text; }
  bool is_attr() const { return type == Attribute; }
  std::string string_value() const {
    if (type == Text || type == Attribute) return value;
    std::string out;
    append_string_value(out);
    return out;
  }
  void append_string_value(std::string& out) const;
};

struct Document {
  std::vector<std::unique_ptr<Node>> pool;
  Node* root = nullptr;  // virtual document node
  Node* document_element() const;  // first element child of root
  void clear() { pool.clear(); root = nullptr; }
  Node* alloc() {
    pool.emplace_back(new Node());
    return pool.back().get();
  }
};

// Parses `src` into `doc`. On failure returns false and fills err/line/col.
// `allow_doctype` defaults to true (EPUB XHTML documents use <!DOCTYPE html>; it is skipped, never fetched
// or expanded). ONIX parsing passes false so any DOCTYPE in an ONIX message is rejected.
bool parse_xml(const std::string& src, Document& doc, std::string& err, int& line, int& col, bool allow_doctype = true);

}  // namespace xb
