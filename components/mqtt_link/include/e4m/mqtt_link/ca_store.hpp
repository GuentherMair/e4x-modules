#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>

#include "e4m/mqtt_link/ca_port.hpp"
#include "e4m/mqtt_link/pem.hpp"

// The CA certificate of the broker, in the settings namespace of NVS: a
// factory reset forgets it. Any task; NVS serialises the calls.
namespace e4m::mqtt_link::ca {

// Parses before it writes; a change is announced as ConfigChanged(mqtt), so a
// running client reconnects with it.
ICaStore& store();

uint32_t tag();  // CRC of the text, never 0 for a stored one; 0 = none

// Zero-terminated copy, nullptr when there is none (or no memory).
std::unique_ptr<char[]> load();

}  // namespace e4m::mqtt_link::ca
