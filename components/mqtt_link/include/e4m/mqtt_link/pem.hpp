#pragma once

#include <cstddef>
#include <string_view>

namespace e4m::mqtt_link {

// Longest stored CA text. JSON escaping adds one byte per line, so it still
// fits a request body (4096).
constexpr size_t kMaxCaPem = 3584;

// Only whole CERTIFICATE blocks with white space between them, at least one.
// Refuses private keys and cut-off files before the real parser sees them.
bool is_certificate_pem(std::string_view pem);

}  // namespace e4m::mqtt_link
