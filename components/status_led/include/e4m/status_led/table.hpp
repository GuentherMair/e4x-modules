#pragma once

#include <array>
#include <cstdint>

#include "e4m/status_led/frame.hpp"
#include "e4m/status_led/state.hpp"

namespace e4m::status_led::table {

// Percent of full scale; no state may be brighter.
inline constexpr uint8_t kBrightnessCapPct = 20;
// PWM duty (0 to 255) of a plain LED. It has a fraction of a WS2812's current,
// so the capped range spans all of it.
inline constexpr uint8_t plain_led_duty(uint8_t level) {
  const uint32_t duty = uint32_t{level} * 100 / kBrightnessCapPct;
  return static_cast<uint8_t>(duty > 255 ? 255 : duty);
}
// Refresh hint for the continuous pulse pattern.
inline constexpr uint64_t kPulseStepUs = 20'000;
// How long AllUp (green) shows after it is entered.
inline constexpr uint64_t kAllUpHoldUs = 3'000'000;

enum class Kind : uint8_t { Solid, Blink, Pulse, DoubleBlink };

struct Spec {
  Kind kind;
  Frame color;       // full-scale colour
  uint8_t pct;       // brightness, percent of full scale
  uint32_t period_ms;
  uint32_t on_ms;    // blink on-time, or each pulse of a double blink
};

// Indexed by State, in enum order. Solid rows ignore the timing fields.
inline constexpr std::array<Spec, kStateCount> kSpecs{{
    {Kind::Blink, {255, 255, 255}, 20, 250, 125},     // OtaInProgress
    {Kind::Solid, {255, 0, 0}, 20, 1000, 1000},       // ResetArmed
    {Kind::Pulse, {0, 0, 255}, 20, 2000, 0},          // SetupMode
    {Kind::Blink, {255, 191, 0}, 20, 1000, 500},      // WifiConnecting
    {Kind::Solid, {0, 255, 255}, 5, 1000, 1000},      // ProductLinkDown
    {Kind::Solid, {0, 255, 0}, 5, 1000, 1000},        // AllUp
    {Kind::DoubleBlink, {255, 0, 0}, 20, 1500, 150},  // Error
}};

}  // namespace e4m::status_led::table
