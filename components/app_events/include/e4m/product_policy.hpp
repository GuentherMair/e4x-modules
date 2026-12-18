#pragma once

#include <cstdint>

// Choices the product header (e4m/product.hpp) makes for the platform.
namespace e4m::product {

// When a device that already has an admin password opens its access point.
// Without an admin password it is always open, the button always works.
enum class ApFallback : uint8_t {
  WhenOffline,  // after 5 min without Wi-Fi, and while no Wi-Fi is configured
  ButtonOnly,   // only for 10 min after the button was held
};

}  // namespace e4m::product
