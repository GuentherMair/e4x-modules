#pragma once

#include <cstdint>

#include "e4m/bus.hpp"
#include "e4m/events.hpp"

namespace e4m::bus {

// An event of which only the newest value matters (bus_latest.hpp).
struct LatestId {
  Base base;
  int32_t id;
  uint8_t size;  // payload size, from the payload type
};

template <class E, class P>
constexpr LatestId latest_id(E id) {
  static_assert(is_event_payload_v<P>);
  return {base_of<E>(), static_cast<int32_t>(id),
          static_cast<uint8_t>(sizeof(P))};
}

}  // namespace e4m::bus
