#pragma once

#include <cstddef>

#include "e4m/mqtt_link/discovery.hpp"

// Home Assistant entities described by a table row, and those every device
// has. A product's catalog combines them with its own.
namespace e4m::mqtt_link {

struct SensorSpec {
  const char* component;  // "sensor" or "binary_sensor"
  const char* object_id;
  const char* name;
  const char* state_suffix;  // topic under the base
  const char* value_template;
  const char* device_class;  // nullptr = none
  const char* unit;          // nullptr = none
  bool measurement;
  bool diagnostic;
  bool enabled_by_default;
};
bool build_sensor(const SensorSpec& s, const DiscoveryContext& ctx,
                  json::Writer& w);

// Wi-Fi signal, uptime, IP address, firmware version.
extern const SensorSpec kSysSensors[4];
// Button `reboot` on sys/set.
bool build_reboot_button(const DiscoveryContext& ctx, json::Writer& w);

}  // namespace e4m::mqtt_link
