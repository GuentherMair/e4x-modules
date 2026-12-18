#pragma once

#include <array>
#include <string_view>

#include "e4m/product_policy.hpp"

// TEST ONLY: the identity of the demo firmware. Every firmware has a
// component `product` with a header like this; docs/product-contract.md.
namespace e4m::product {

inline constexpr std::string_view kNamePrefix = "demo";
inline constexpr const char* kNvsNamespace = "demo";
inline constexpr std::array<const char*, 1> kExtraNvsNamespaces{"demo_x"};
inline constexpr std::string_view kBaseTopic = "demo/{host}";
inline constexpr std::string_view kDeviceIdPrefix = "demo_";
inline constexpr std::string_view kManufacturer = "e4x-modules";
inline constexpr std::string_view kModel = "Demo unit";

// The debug stream switch in REST: PUT /api/debug {"frames":true}.
inline constexpr const char* kTraceName = "frames";

inline constexpr int kButtonPin = 9;
inline constexpr int kLedPin = 10;

inline constexpr ApFallback kApFallback = ApFallback::WhenOffline;

}  // namespace e4m::product
