#pragma once

#include <string>
#include <vector>

#include "e4m/mqtt_link/bridge_core.hpp"

namespace e4m::fakes {

struct RecordedMessage {
  std::string topic;
  std::string payload;
  uint8_t qos;
  bool retain;
};

class RecordingTransport final : public mqtt_link::ITransport {
 public:
  bool accept = true;
  std::vector<RecordedMessage> sent;
  std::vector<std::pair<std::string, uint8_t>> subs;

  bool publish(std::string_view topic, std::string_view payload, uint8_t qos,
               bool retain) override {
    if (!accept) return false;
    sent.push_back({std::string(topic), std::string(payload), qos, retain});
    return true;
  }
  bool subscribe(std::string_view topic, uint8_t qos) override {
    if (!accept) return false;
    subs.emplace_back(std::string(topic), qos);
    return true;
  }
  // The newest payload on `topic`, "" when there is none.
  std::string last(std::string_view topic) const {
    for (auto it = sent.rbegin(); it != sent.rend(); ++it) {
      if (it->topic == topic) return it->payload;
    }
    return "";
  }
  size_t count(std::string_view topic) const {
    size_t n = 0;
    for (const auto& m : sent) n += m.topic == topic ? 1u : 0u;
    return n;
  }
};

class CoreSinkFake final : public mqtt_link::ICoreSink {
 public:
  unsigned reboots = 0;
  std::optional<bool> mqtt_log;
  std::optional<bool> trace;
  void request_reboot() override { ++reboots; }
  void set_debug(std::optional<bool> l, std::optional<bool> t) override {
    mqtt_log = l;
    trace = t;
  }
};

class SysInfoFake final : public mqtt_link::ISysInfo {
 public:
  mqtt_link::SysInfo read() const override { return {182000, "power_on"}; }
};

}  // namespace e4m::fakes
