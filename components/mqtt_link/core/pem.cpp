#include "e4m/mqtt_link/pem.hpp"

namespace e4m::mqtt_link {
namespace {

constexpr std::string_view kBegin = "-----BEGIN CERTIFICATE-----";
constexpr std::string_view kEnd = "-----END CERTIFICATE-----";

bool is_space(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool is_base64(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
         (c >= '0' && c <= '9') || c == '+' || c == '/' || c == '=';
}

void skip_space(std::string_view& s) {
  while (!s.empty() && is_space(s.front())) s.remove_prefix(1);
}

bool take(std::string_view& s, std::string_view word) {
  if (s.substr(0, word.size()) != word) return false;
  s.remove_prefix(word.size());
  return true;
}

}  // namespace

bool is_certificate_pem(std::string_view s) {
  if (s.size() > kMaxCaPem) return false;
  skip_space(s);
  if (s.empty()) return false;
  while (!s.empty()) {
    if (!take(s, kBegin)) return false;
    size_t body = 0;
    while (!s.empty() && (is_space(s.front()) || is_base64(s.front()))) {
      if (!is_space(s.front())) ++body;
      s.remove_prefix(1);
    }
    if (body == 0 || body % 4 != 0 || !take(s, kEnd)) return false;
    skip_space(s);
  }
  return true;
}

}  // namespace e4m::mqtt_link
