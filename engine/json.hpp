// BookA11y Bridge — minimal JSON reader/escaping helpers (no external dependencies).
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace bn {

struct JValue {
  enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
  bool b = false;
  double num = 0;
  std::string str;
  std::vector<JValue> arr;
  std::vector<std::pair<std::string, JValue>> obj;

  const JValue* get(const std::string& k) const {
    if (type != Obj) return nullptr;
    for (const auto& kv : obj)
      if (kv.first == k) return &kv.second;
    return nullptr;
  }
  std::string s(const std::string& k, const std::string& def = "") const {
    const JValue* v = get(k);
    return (v && v->type == Str) ? v->str : def;
  }
  double n(const std::string& k, double def = 0) const {
    const JValue* v = get(k);
    return (v && v->type == Num) ? v->num : def;
  }
  bool is_null() const { return type == Null; }
};

class JParse {
 public:
  explicit JParse(const std::string& s) : s_(s) {}
  bool parse(JValue& out) {
    ws();
    if (!value(out)) return false;
    ws();
    return i_ == s_.size();
  }
  const std::string& error() const { return err_; }

 private:
  const std::string& s_;
  size_t i_ = 0;
  std::string err_;

  void ws() {
    while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\t' || s_[i_] == '\n' || s_[i_] == '\r')) ++i_;
  }
  bool fail(const char* m) {
    if (err_.empty()) err_ = m;
    return false;
  }
  bool value(JValue& out) {
    ws();
    if (i_ >= s_.size()) return fail("unexpected end of JSON");
    char c = s_[i_];
    if (c == '{') return object(out);
    if (c == '[') return array(out);
    if (c == '"') {
      out.type = JValue::Str;
      return string(out.str);
    }
    if (c == 't' && s_.compare(i_, 4, "true") == 0) {
      i_ += 4;
      out.type = JValue::Bool;
      out.b = true;
      return true;
    }
    if (c == 'f' && s_.compare(i_, 5, "false") == 0) {
      i_ += 5;
      out.type = JValue::Bool;
      out.b = false;
      return true;
    }
    if (c == 'n' && s_.compare(i_, 4, "null") == 0) {
      i_ += 4;
      out.type = JValue::Null;
      return true;
    }
    if (c == '-' || (c >= '0' && c <= '9')) return number(out);
    return fail("unexpected token in JSON");
  }
  bool string(std::string& out) {
    if (i_ >= s_.size() || s_[i_] != '"') return fail("expected string");
    ++i_;
    out.clear();
    while (i_ < s_.size()) {
      char c = s_[i_++];
      if (c == '"') return true;
      if (c == '\\') {
        if (i_ >= s_.size()) return fail("bad escape");
        char e = s_[i_++];
        switch (e) {
          case '"': out += '"'; break;
          case '\\': out += '\\'; break;
          case '/': out += '/'; break;
          case 'b': out += '\b'; break;
          case 'f': out += '\f'; break;
          case 'n': out += '\n'; break;
          case 'r': out += '\r'; break;
          case 't': out += '\t'; break;
          case 'u': {
            if (i_ + 4 > s_.size()) return fail("bad \\u escape");
            unsigned cp = 0;
            for (int k = 0; k < 4; ++k) {
              char h = s_[i_++];
              cp <<= 4;
              if (h >= '0' && h <= '9') cp |= (unsigned)(h - '0');
              else if (h >= 'a' && h <= 'f') cp |= (unsigned)(h - 'a' + 10);
              else if (h >= 'A' && h <= 'F') cp |= (unsigned)(h - 'A' + 10);
              else return fail("bad \\u escape");
            }
            if (cp < 0x80) out += (char)cp;
            else if (cp < 0x800) {
              out += (char)(0xC0 | (cp >> 6));
              out += (char)(0x80 | (cp & 0x3F));
            } else {
              out += (char)(0xE0 | (cp >> 12));
              out += (char)(0x80 | ((cp >> 6) & 0x3F));
              out += (char)(0x80 | (cp & 0x3F));
            }
            break;
          }
          default: return fail("bad escape");
        }
      } else if ((unsigned char)c < 0x20) {
        return fail("control character in JSON string");
      } else {
        out += c;
      }
    }
    return fail("unterminated string");
  }
  bool number(JValue& out) {
    size_t start = i_;
    if (s_[i_] == '-') ++i_;
    while (i_ < s_.size() && s_[i_] >= '0' && s_[i_] <= '9') ++i_;
    if (i_ < s_.size() && s_[i_] == '.') {
      ++i_;
      while (i_ < s_.size() && s_[i_] >= '0' && s_[i_] <= '9') ++i_;
    }
    if (i_ < s_.size() && (s_[i_] == 'e' || s_[i_] == 'E')) {
      ++i_;
      if (i_ < s_.size() && (s_[i_] == '+' || s_[i_] == '-')) ++i_;
      while (i_ < s_.size() && s_[i_] >= '0' && s_[i_] <= '9') ++i_;
    }
    if (i_ == start) return fail("bad number");
    out.type = JValue::Num;
    out.num = std::strtod(s_.substr(start, i_ - start).c_str(), nullptr);
    return true;
  }
  bool array(JValue& out) {
    out.type = JValue::Arr;
    ++i_;
    ws();
    if (i_ < s_.size() && s_[i_] == ']') {
      ++i_;
      return true;
    }
    while (true) {
      JValue v;
      if (!value(v)) return false;
      out.arr.push_back(std::move(v));
      ws();
      if (i_ >= s_.size()) return fail("unterminated array");
      if (s_[i_] == ']') {
        ++i_;
        return true;
      }
      if (s_[i_] != ',') return fail("expected ',' in array");
      ++i_;
    }
  }
  bool object(JValue& out) {
    out.type = JValue::Obj;
    ++i_;
    ws();
    if (i_ < s_.size() && s_[i_] == '}') {
      ++i_;
      return true;
    }
    while (true) {
      ws();
      std::string k;
      if (!string(k)) return false;
      ws();
      if (i_ >= s_.size() || s_[i_] != ':') return fail("expected ':' in object");
      ++i_;
      JValue v;
      if (!value(v)) return false;
      out.obj.emplace_back(std::move(k), std::move(v));
      ws();
      if (i_ >= s_.size()) return fail("unterminated object");
      if (s_[i_] == '}') {
        ++i_;
        return true;
      }
      if (s_[i_] != ',') return fail("expected ',' in object");
      ++i_;
    }
  }
};

inline bool json_parse(const std::string& s, JValue& out, std::string& err) {
  JParse p(s);
  if (!p.parse(out)) {
    err = p.error();
    return false;
  }
  return true;
}

// Escapes a UTF-8 string for inclusion in a JSON string literal.
inline std::string jesc(const std::string& s) {
  std::string o;
  o.reserve(s.size() + 16);
  for (unsigned char c : s) {
    switch (c) {
      case '"': o += "\\\""; break;
      case '\\': o += "\\\\"; break;
      case '\n': o += "\\n"; break;
      case '\r': o += "\\r"; break;
      case '\t': o += "\\t"; break;
      case '\b': o += "\\b"; break;
      case '\f': o += "\\f"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof buf, "\\u%04x", (unsigned)c);
          o += buf;
        } else {
          o += (char)c;
        }
    }
  }
  return o;
}

inline std::string jstr(const std::string& s) { return "\"" + jesc(s) + "\""; }

}  // namespace bn
