#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace e4m::mqtt_link {

// The CA certificate that the MQTT broker's certificate is checked against.
class ICaStore {
 public:
  enum class Result : uint8_t { Ok, NotACertificate, Storage };
  virtual ~ICaStore() = default;
  virtual size_t size() const = 0;  // 0 = none stored
  // The image carries the public CAs: they count while none is stored.
  virtual bool has_public() const = 0;
  // PEM text, one or more certificates; empty removes what is stored.
  virtual Result store(std::string_view pem) = 0;
};

}  // namespace e4m::mqtt_link
