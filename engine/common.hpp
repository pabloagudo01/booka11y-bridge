// Shared helpers for the BookA11y Bridge engine.
#pragma once
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <string>
#include <vector>

namespace bn {

struct Issue {
  std::string id;
  std::string severity;  // error | warning | info
  std::string area;      // onix | epub | cross
  std::string title;
  std::string detail;
  std::string suggestion;
  std::vector<std::string> evidence;
};

inline std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && (unsigned char)s[a] <= ' ') ++a;
  while (b > a && (unsigned char)s[b - 1] <= ' ') --b;
  return s.substr(a, b - a);
}
inline std::string lower(std::string s) {
  for (char& c : s) c = (char)std::tolower((unsigned char)c);
  return s;
}
inline std::vector<std::string> split_ws(const std::string& s) {
  std::vector<std::string> out;
  std::string cur;
  for (char c : s) {
    if ((unsigned char)c <= ' ') {
      if (!cur.empty()) {
        out.push_back(cur);
        cur.clear();
      }
    } else {
      cur += c;
    }
  }
  if (!cur.empty()) out.push_back(cur);
  return out;
}
inline bool contains(const std::vector<std::string>& v, const std::string& x) {
  return std::find(v.begin(), v.end(), x) != v.end();
}
inline std::string join(const std::vector<std::string>& v, const std::string& sep) {
  std::string o;
  for (size_t i = 0; i < v.size(); ++i) {
    if (i) o += sep;
    o += v[i];
  }
  return o;
}
inline bool starts_with(const std::string& s, const std::string& p) { return s.compare(0, p.size(), p) == 0; }
inline bool ends_with(const std::string& s, const std::string& p) {
  return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}

// ---- ISBN helpers ----
inline std::string isbn13_from_10(const std::string& d10) {
  if (d10.size() != 10) return "";
  std::string core = "978" + d10.substr(0, 9);
  int sum = 0;
  for (int i = 0; i < 12; ++i) sum += (core[i] - '0') * (i % 2 == 0 ? 1 : 3);
  int chk = (10 - sum % 10) % 10;
  return core + char('0' + chk);
}

// Returns a normalised ISBN-13 (digits only) or "" when `raw` is not a valid ISBN.
inline std::string normalize_isbn(const std::string& raw) {
  std::string d;
  for (unsigned char c : raw) {
    if (c >= '0' && c <= '9') d += (char)c;
    else if (c == 'X' || c == 'x') {
      if (d.size() == 9) d += 'X';
    }
  }
  std::string digits;
  for (char c : raw)
    if (c >= '0' && c <= '9') digits += c;
  if (digits.size() == 13 && (starts_with(digits, "978") || starts_with(digits, "979"))) {
    int sum = 0;
    for (int i = 0; i < 12; ++i) sum += (digits[i] - '0') * (i % 2 == 0 ? 1 : 3);
    if ((10 - sum % 10) % 10 == digits[12] - '0') return digits;
    return "";
  }
  if (d.size() == 10) {
    int sum = 0;
    for (int i = 0; i < 9; ++i) sum += (d[i] - '0') * (10 - i);
    int chk = (11 - sum % 11) % 11;
    bool ok = (chk == 10 && d[9] == 'X') || (chk < 10 && d[9] - '0' == chk);
    if (!ok) return "";
    if (d[9] == 'X') d[9] = '0';  // not reached for valid 10-digit path
    return isbn13_from_10(d);
  }
  return "";
}

inline std::string norm_title(const std::string& t) {
  std::string o;
  for (unsigned char c : t) {
    if (std::isalnum(c)) o += (char)std::tolower(c);
  }
  return o;
}

}  // namespace bn
