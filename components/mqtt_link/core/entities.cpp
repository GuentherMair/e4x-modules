#include "e4m/mqtt_link/entities.hpp"

namespace e4m::mqtt_link {

using json::Writer;

// A missing field reads as `None` (unknown) instead of an empty string.
const SensorSpec kSysSensors[4] = {
    {"sensor", "wifi_rssi", "Wi-Fi signal", "sys/state",
     "{{ value_json.rssi|default('None') }}", "signal_strength", "dBm", true,
     true, true},
    {"sensor", "uptime", "Uptime", "sys/state",
     "{{ value_json.uptime_s|default('None') }}", "duration", "s", false,
     true, false},
    {"sensor", "ip", "IP address", "sys/state",
     "{{ value_json.ip|default('None') }}", nullptr, nullptr, false, true,
     false},
    {"sensor", "firmware", "Firmware", "sys/state",
     "{{ value_json.fw|default('None') }}", nullptr, nullptr, false, true,
     false},
};

bool build_sensor(const SensorSpec& s, const DiscoveryContext& ctx,
                  Writer& w) {
  w.begin_object();
  write_entity_header(w, ctx, s.object_id, s.name);
  write_availability(w, {{"availability"}});
  write_rel_topic(w, "state_topic", s.state_suffix);
  w.key("value_template").value(s.value_template);
  if (s.device_class) w.key("device_class").value(s.device_class);
  if (s.unit) w.key("unit_of_measurement").value(s.unit);
  if (s.measurement) w.key("state_class").value("measurement");
  if (s.diagnostic) w.key("entity_category").value("diagnostic");
  if (!s.enabled_by_default) w.key("enabled_by_default").value(false);
  w.end_object();
  return w.complete();
}

bool build_reboot_button(const DiscoveryContext& ctx, Writer& w) {
  w.begin_object();
  write_entity_header(w, ctx, "reboot", "Reboot");
  write_availability(w, {{"availability"}});
  write_rel_topic(w, "command_topic", "sys/set");
  w.key("payload_press").value("{\"reboot\":true}");
  w.key("device_class").value("restart");
  w.key("entity_category").value("config");
  w.key("qos").value(1);
  w.end_object();
  return w.complete();
}

}  // namespace e4m::mqtt_link
