#include <unity.h>

#include "e4m/bus.hpp"
#include "e4m/product_events.hpp"

void test_bus_header_compiles_and_maps_bases() {
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(e4m::bus::Base::Product0),
                          static_cast<uint8_t>(
                              e4m::bus::base_of<e4m::DemoEvent>()));
  TEST_ASSERT_EQUAL_UINT8(static_cast<uint8_t>(e4m::bus::Base::Ui),
                          static_cast<uint8_t>(
                              e4m::bus::base_of<e4m::UiEvent>()));
  // Sys, Net, Mqtt, Ui and four product slots.
  TEST_ASSERT_EQUAL_UINT(8, e4m::bus::kBaseCount);
}
