#pragma once

#include <cmath>
#include <cstdint>
#include <optional>

// Vocabulary shared by the platform components of every firmware. Pure, no
// IDF, no product knowledge: products add their own types in their own
// headers.
namespace e4m {

constexpr float kNaN = __builtin_nanf("");

enum class CmdOrigin : uint8_t { Rest, Mqtt, Ui, Auto };
enum class CmdResult : uint8_t { Applied, Rejected, Failed };

enum class RebootReason : uint8_t {
  User, Config, Ota, Watchdog, Mqtt, FactoryReset
};
// Settings groups. Products number theirs from FirstProduct (product_group).
enum class ConfigGroup : uint8_t { Net, Mqtt, Auth, FirstProduct = 16 };
constexpr ConfigGroup product_group(uint8_t n) {
  return static_cast<ConfigGroup>(
      static_cast<uint8_t>(ConfigGroup::FirstProduct) + n);
}

enum class OtaState : uint8_t { Idle, Receiving, Verifying, Done, Failed };
enum class NetDownReason : uint8_t { LinkLost, AuthFail, NoAp, Other };

}  // namespace e4m
