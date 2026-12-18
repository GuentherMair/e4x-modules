#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <string_view>

// Wire tokens of an enum whose values count up from 0: the table index is
// the value. Products build their to_token()/parse_*() on these two.
namespace e4m {

// Out of range yields an empty token.
template <typename E, std::size_t N>
constexpr std::string_view token_of(
    const std::array<std::string_view, N>& table, E v) {
  const auto i = static_cast<std::size_t>(v);
  return i < N ? table[i] : std::string_view();
}

namespace detail {
// Tokens are ASCII lower case; only A-Z is folded, so any non-ASCII or NUL
// byte can never equal a token character.
constexpr char fold(char c) {
  return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
}
constexpr bool equals_token(std::string_view s, std::string_view token) {
  if (s.size() != token.size()) return false;
  for (std::size_t i = 0; i < s.size(); ++i) {
    if (fold(s[i]) != token[i]) return false;
  }
  return true;
}
}  // namespace detail

// Ignores case. An empty text never matches, nor does an empty table entry.
template <typename E, std::size_t N>
constexpr std::optional<E> parse_token(
    const std::array<std::string_view, N>& table, std::string_view s) {
  if (s.empty()) return std::nullopt;
  for (std::size_t i = 0; i < N; ++i) {
    if (detail::equals_token(s, table[i])) return static_cast<E>(i);
  }
  return std::nullopt;
}

}  // namespace e4m
