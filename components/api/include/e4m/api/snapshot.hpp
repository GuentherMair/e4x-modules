#pragma once

#include <cstdint>
#include <mutex>
#include <string_view>

#include "e4m/api/platform_state.hpp"
#include "e4m/units/local_time.hpp"

namespace e4m::api {

struct PlatformState {
  NetSnapshot net;
  SysSnapshot sys;
  units::TzRule tz;  // net.tz_*: turns the clock into local time
};

// Thread-safe copy of what every device reports. Writers are the bus handlers of the
// api glue; readers are the httpd task (GET /api/state) and the SSE task.
// Every method holds the mutex only for a struct copy.
class Snapshot {
 public:
  Snapshot() = default;
  Snapshot(const Snapshot&) = delete;
  Snapshot& operator=(const Snapshot&) = delete;

  void init(std::string_view fw);

  PlatformState get() const;
  uint8_t ota_percent() const;

  void set_tz(const units::TzRule& tz);
  void set_clock_12h(bool clock_12h);
  void set_sta_up(uint32_t ip4, int8_t rssi);
  void set_sta_down();
  void set_rssi(int8_t rssi);
  void set_ap(bool up);
  void set_mqtt(bool connected);
  void set_setup(bool active);
  void set_ota(OtaState state, uint8_t percent);

 private:
  mutable std::mutex mu_;
  PlatformState s_;
  uint8_t ota_percent_ = 0;
};

}  // namespace e4m::api
