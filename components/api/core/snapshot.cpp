#include "e4m/api/snapshot.hpp"

namespace e4m::api {

void Snapshot::init(std::string_view fw) {
  std::lock_guard<std::mutex> g(mu_);
  s_.sys.fw = fw;
}

PlatformState Snapshot::get() const {
  std::lock_guard<std::mutex> g(mu_);
  return s_;
}

uint8_t Snapshot::ota_percent() const {
  std::lock_guard<std::mutex> g(mu_);
  return ota_percent_;
}

void Snapshot::set_tz(const units::TzRule& tz) {
  std::lock_guard<std::mutex> g(mu_);
  s_.tz = tz;
}

void Snapshot::set_clock_12h(bool clock_12h) {
  std::lock_guard<std::mutex> g(mu_);
  s_.sys.clock_12h = clock_12h;
}

void Snapshot::set_sta_up(uint32_t ip4, int8_t rssi) {
  std::lock_guard<std::mutex> g(mu_);
  s_.net.sta_up = true;
  s_.net.ip4 = ip4;
  s_.net.rssi = rssi;
}

void Snapshot::set_sta_down() {
  std::lock_guard<std::mutex> g(mu_);
  s_.net.sta_up = false;
  s_.net.ip4 = 0;
  s_.net.rssi = 0;
}

void Snapshot::set_rssi(int8_t rssi) {
  std::lock_guard<std::mutex> g(mu_);
  if (s_.net.sta_up) s_.net.rssi = rssi;
}

void Snapshot::set_ap(bool up) {
  std::lock_guard<std::mutex> g(mu_);
  s_.net.ap = up;
}

void Snapshot::set_mqtt(bool connected) {
  std::lock_guard<std::mutex> g(mu_);
  s_.net.mqtt = connected;
}

void Snapshot::set_setup(bool active) {
  std::lock_guard<std::mutex> g(mu_);
  s_.sys.setup = active;
}

void Snapshot::set_ota(OtaState state, uint8_t percent) {
  std::lock_guard<std::mutex> g(mu_);
  s_.sys.ota = state;
  ota_percent_ = percent;
}

}  // namespace e4m::api
