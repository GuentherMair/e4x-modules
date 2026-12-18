#pragma once

#include <cstdint>
#include <string_view>

#include "e4m/mqtt_link/config.hpp"
#include "e4m/net/naming.hpp"
#include "e4m/settings/group_mqtt.hpp"

namespace e4m::mqtt_link {

// Broker connection parameters, secrets included. The client is restarted
// when this value changes. Never log it.
struct Connection {
  net::Text<settings::kHostMax> host;
  uint16_t port = 1883;
  net::Text<settings::kCredentialMax> user;
  net::Text<settings::kCredentialMax> password;
  net::Text<settings::kHostnameMax> client_id;  // the effective hostname
  bool tls = false;
  uint32_t ca_tag = 0;  // changes with the stored CA certificate, 0 = none

  bool wanted() const { return !host.view().empty(); }
  bool operator==(const Connection& o) const {
    return host.view() == o.host.view() && port == o.port &&
           user.view() == o.user.view() &&
           password.view() == o.password.view() &&
           client_id.view() == o.client_id.view() && tls == o.tls &&
           ca_tag == o.ca_tag;
  }
  bool operator!=(const Connection& o) const { return !(*this == o); }
  void wipe() {
    static const char kZeros[settings::kCredentialMax] = {};
    password.assign(std::string_view(kZeros, sizeof kZeros));
    password.assign({});
    user.assign(std::string_view(kZeros, sizeof kZeros));
    user.assign({});
  }
};

// Header only on purpose: the host build of mqtt_link must not need the
// settings and net libraries unless a test includes this file.
// `ca_tag` counts only with TLS: without it a new certificate changes nothing.
inline Connection make_connection(const settings::MqttSettings& m,
                                  std::string_view effective_hostname,
                                  uint32_t ca_tag) {
  Connection c;
  c.host.assign(m.host.view());
  c.port = m.port;
  c.user.assign(m.user.view());
  c.password.assign(m.password.view());
  c.client_id.assign(effective_hostname);
  c.tls = m.tls;
  c.ca_tag = m.tls ? ca_tag : 0;
  return c;
}

// Last 3 MAC bytes as lowercase hex: the node id of Home Assistant discovery.
inline net::Text<6> node_id(const net::Mac& mac) {
  static const char kHex[] = "0123456789abcdef";
  char out[6];
  for (size_t i = 0; i < 3; ++i) {
    out[2 * i] = kHex[mac[3 + i] >> 4];
    out[2 * i + 1] = kHex[mac[3 + i] & 0x0F];
  }
  net::Text<6> t;
  t.assign(std::string_view(out, 6));
  return t;
}

// What the glue knows about this device.
struct DeviceFacts {
  net::Mac mac{};
  std::string_view fw_version;
};

// Assembles the EngineConfig from the settings. The views inside the result
// point into this object: keep it alive and unchanged.
class EngineConfigBuilder {
 public:
  const EngineConfig& build(const settings::MqttSettings& m,
                            std::string_view stored_hostname,
                            const DeviceFacts& facts) {
    base_.assign(m.base_topic.view());
    prefix_.assign(m.discovery_prefix.view());
    host_ = net::effective_hostname(stored_hostname, facts.mac);
    node_ = node_id(facts.mac);
    fw_.assign(facts.fw_version.substr(0, 32));
    cfg_.base_topic_template = base_.view();
    cfg_.hostname = host_.view();
    cfg_.discovery = m.discovery;
    cfg_.discovery_prefix = prefix_.view();
    cfg_.node_id = node_.view();
    cfg_.fw_version = fw_.view();
    return cfg_;
  }

 private:
  net::Text<settings::kBaseTopicMax> base_;
  net::Text<settings::kHostnameMax> host_;
  net::Text<settings::kPrefixMax> prefix_;
  net::Text<6> node_;
  net::Text<32> fw_;
  EngineConfig cfg_;
};

}  // namespace e4m::mqtt_link
