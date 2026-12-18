#pragma once

#include "e4m/status_led/state.hpp"

namespace e4m::status_led {

struct Deps {
  bool led_enabled = true;    // a setting of the product, if it has one
  bool wifi_expected = true;  // an SSID is configured
  bool mqtt_expected = false;  // an MQTT host is configured
};

// Drives the WS2812 at product::kLedPin (RMT). Derives states from bus events;
// see the mapping at the top of src/status_led_idf.cpp. Subscribe before
// the events of interest are posted, so start it early. Idempotent.
bool start(const Deps& deps);

// Thread-safe. The LED setting changed. Safety states (OTA, reset armed)
// still show while disabled.
void set_enabled(bool enabled);

// Thread-safe. The configuration changed what "everything up" requires.
void set_expected(bool wifi, bool mqtt);

// Thread-safe. The link to the controlled machine is up (its bus, its sensors).
// A product without such a link calls it once with true.
void set_product_link(bool up);

// Thread-safe. A latched fault (safe mode, bus headroom): shows Error
// unless OTA, reset, setup or Wi-Fi connecting outrank it, and hides AllUp.
void set_fault(bool on);

// Thread-safe. States owned by the caller (for example a latched Error);
// they are OR-ed with the derived ones.
void set_states(StateSet states);

}  // namespace e4m::status_led
