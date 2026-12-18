#pragma once

#include "e4m/settings/group_auth.hpp"
#include "e4m/settings/group_mqtt.hpp"
#include "e4m/settings/group_net.hpp"
#include "e4m/settings/settings_set.hpp"

namespace e4m::settings {

// The groups of a firmware: the platform's net, mqtt and auth plus those of
// the product. The product's e4m/product_settings.hpp names the result:
//   class Settings : public PlatformSettings<MyCodec> { using ...; };
template <class... ProductCodecs>
class PlatformSettings
    : public SettingsSet<NetCodec, MqttCodec, AuthCodec, ProductCodecs...> {
 public:
  using Base = SettingsSet<NetCodec, MqttCodec, AuthCodec, ProductCodecs...>;
  using Base::Base;

  // Full values, secrets included: for the owning component only. Use
  // view<C>() for anything that leaves the device.
  const NetSettings& net() const { return this->template get<NetCodec>(); }
  const MqttSettings& mqtt() const { return this->template get<MqttCodec>(); }
  const AuthRecord& auth() const { return this->template get<AuthCodec>(); }
};

}  // namespace e4m::settings

#include "e4m/product_settings.hpp"
