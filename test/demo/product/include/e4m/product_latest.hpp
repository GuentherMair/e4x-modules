#pragma once

#include "e4m/bus_latest_id.hpp"
#include "e4m/product_events.hpp"

// TEST ONLY: the demo events of which only the newest value matters.
namespace e4m::product {

inline constexpr bus::LatestId kLatest[] = {
    bus::latest_id<DemoEvent, DemoStateEvt>(DemoEvent::State),
};

}  // namespace e4m::product
