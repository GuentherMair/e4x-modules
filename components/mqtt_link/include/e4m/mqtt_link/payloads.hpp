#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "e4m/json/json.hpp"

// The documents every device publishes or accepts under its base topic.
namespace e4m::mqtt_link {

constexpr size_t kMaxStatePayload = 512;
constexpr std::string_view kOnline = "online";
constexpr std::string_view kOffline = "offline";

// Each writer returns false when the document did not fit.
struct SysStateView {
  std::string_view fw;
  std::optional<uint32_t> ip4;  // network byte order, as in StaUp
  std::optional<int> rssi;
  uint64_t uptime_s = 0;
  uint32_t heap_free = 0;
  std::string_view reset;
};
bool write_sys_state(json::Writer& w, const SysStateView& v);

struct ResultView {
  uint32_t id = 0;
  bool ok = false;
  std::string_view error;  // token; empty when ok
};
bool write_result(json::Writer& w, const ResultView& v);

// Dotted quad of an address in network byte order. out gets <= 15 chars.
size_t format_ip4(uint32_t ip4, char (&out)[16]);

enum class CmdParseError : uint8_t {
  None,
  Json,     // not parsable (syntax, duplicate key, too deep, ...)
  Invalid,  // parsable but wrong type, bad token, or nothing recognised
  Range,    // a number outside its limits, where the parser knows them
};

// {"reboot":true,"debug":{"mqtt_log":bool,"<product::kTraceName>":bool}}
struct SysSetParse {
  CmdParseError error = CmdParseError::None;
  bool reboot = false;  // only a JSON `true` counts
  std::optional<bool> mqtt_log;
  std::optional<bool> trace;
};
SysSetParse parse_sys_set(std::string_view payload);

}  // namespace e4m::mqtt_link
