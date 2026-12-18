#pragma once

#include <cstdint>
#include <string_view>

namespace e4m::mqtt_link {

// Never blocks: the client queues. false = not accepted (queue full, link
// down); the caller keeps the latest value and retries later.
// Topic and payload views are valid only during the call: copy them.
class ITransport {
 public:
  virtual ~ITransport() = default;
  virtual bool publish(std::string_view topic, std::string_view payload,
                       uint8_t qos, bool retain) = 0;
  virtual bool subscribe(std::string_view topic, uint8_t qos) = 0;
};

// What the broker publishes when the device disappears.
struct Lwt {
  std::string_view topic;
  std::string_view payload;
  uint8_t qos = 1;
  bool retain = true;
};

}  // namespace e4m::mqtt_link
