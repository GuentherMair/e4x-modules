#pragma once

#include <cstdint>
#include <optional>

#include "e4m/bus.hpp"
#include "e4m/events.hpp"

// TEST ONLY: types and events of the demo firmware.
namespace e4m {

enum class Power : uint8_t { Off, On };
enum class CmdReason : uint8_t { None, Range, Invalid, Timeout, Busy };

struct DemoState {
  Power power = Power::Off;
  uint8_t speed = 0;
  bool filter = false;
  bool error = false;
  bool busy = false;
  friend bool operator==(const DemoState& a, const DemoState& b) {
    return a.power == b.power && a.speed == b.speed &&
           a.filter == b.filter && a.error == b.error && a.busy == b.busy;
  }
  friend bool operator!=(const DemoState& a, const DemoState& b) {
    return !(a == b);
  }
};

struct DemoPatch {
  std::optional<Power> power;
  std::optional<uint8_t> speed;
  bool empty() const { return !power && !speed; }
};

enum class DemoEvent : int32_t { State, CmdResult, Frame };
enum class CmdEvent : int32_t { DemoSet };

struct DemoStateEvt { DemoState state; };
struct DemoCmdResult {
  uint32_t cmd_id;
  CmdResult result;
  CmdReason reason;
};
struct DemoSetCmd {
  uint32_t cmd_id;
  CmdOrigin origin;
  DemoPatch patch;
};

static_assert(is_event_payload_v<DemoStateEvt>);
static_assert(is_event_payload_v<DemoCmdResult>);
static_assert(is_event_payload_v<DemoSetCmd>);

namespace bus {
template <> constexpr Base base_of<DemoEvent>() { return Base::Product0; }
template <> constexpr Base base_of<CmdEvent>() { return Base::Product1; }
}  // namespace bus

}  // namespace e4m
