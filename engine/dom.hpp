// DOM helpers over the strict XML parser in xml.hpp (EUPL-1.2, Track K engine).
#pragma once
#include <string>
#include <vector>

#include "common.hpp"
#include "xml.hpp"

namespace bn {

inline bool el_is(const xb::Node* n, const std::string& local) {
  return n && n->type == xb::Node::Element && n->local == local;
}

inline std::vector<xb::Node*> child_elements(const xb::Node* n) {
  std::vector<xb::Node*> out;
  if (!n) return out;
  for (xb::Node* c : n->children)
    if (c->type == xb::Node::Element) out.push_back(c);
  return out;
}

inline xb::Node* first_child(const xb::Node* n, const std::string& local) {
  if (!n) return nullptr;
  for (xb::Node* c : n->children)
    if (c->type == xb::Node::Element && c->local == local) return c;
  return nullptr;
}

inline std::vector<xb::Node*> children_named(const xb::Node* n, const std::string& local) {
  std::vector<xb::Node*> out;
  if (!n) return out;
  for (xb::Node* c : n->children)
    if (c->type == xb::Node::Element && c->local == local) out.push_back(c);
  return out;
}

inline std::string attr(const xb::Node* n, const std::string& local, const std::string& uri = "") {
  if (!n) return "";
  for (xb::Node* a : n->attrs)
    if (a->local == local && (uri.empty() || a->uri == uri)) return a->value;
  return "";
}

inline bool has_attr(const xb::Node* n, const std::string& local) {
  if (!n) return false;
  for (xb::Node* a : n->attrs)
    if (a->local == local) return true;
  return false;
}

// Concatenated text of direct text children.
inline std::string text_of(const xb::Node* n) {
  std::string out;
  if (!n) return out;
  for (xb::Node* c : n->children)
    if (c->type == xb::Node::Text || c->type == xb::Node::Element) out += c->string_value();
  return out;
}

inline std::string child_text(const xb::Node* n, const std::string& local) {
  xb::Node* c = first_child(n, local);
  return c ? text_of(c) : std::string();
}

inline void collect_desc(const xb::Node* n, const std::string& local, std::vector<xb::Node*>& out) {
  if (!n) return;
  for (xb::Node* c : n->children) {
    if (c->type != xb::Node::Element) continue;
    if (c->local == local) out.push_back(c);
    collect_desc(c, local, out);
  }
}

inline std::vector<xb::Node*> descendants(const xb::Node* n, const std::string& local) {
  std::vector<xb::Node*> out;
  collect_desc(n, local, out);
  return out;
}

// `epub:type` (or any attribute whose local name is `type` and value has token) helper.
inline bool type_token_has(const xb::Node* n, const std::string& token) {
  if (!n) return false;
  for (xb::Node* a : n->attrs) {
    if (a->local == "type" && (a->uri == "http://www.idpf.org/2007/ops" || a->prefix == "epub")) {
      for (const auto& t : split_ws(a->value))
        if (t == token) return true;
    }
  }
  return false;
}

}  // namespace bn
