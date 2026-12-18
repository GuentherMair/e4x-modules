#include "e4m/mqtt_link/client.hpp"

#include <cstring>
#include <iterator>

#include "e4m/mqtt_link/ca_store.hpp"
#include "e4m/mqtt_link/discovery.hpp"
#include "esp_log.h"
#include "mqtt_client.h"
#include "sdkconfig.h"
#if CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
#include "esp_crt_bundle.h"
#endif

// An old generated sdkconfig.<env> wins over sdkconfig.defaults.
#if !CONFIG_MQTT_TRANSPORT_SSL
#error "TLS is off: see docs/mqtt-tls.md, and delete the old sdkconfig.<env>"
#endif

namespace e4m::mqtt_link {
namespace {

const char* const kTag = "mqtt_link";

constexpr int kKeepAliveS = 30;
constexpr int kReconnectMs = 5000;
constexpr int kNetworkTimeoutMs = 10000;
constexpr int kClientBuffer = 1024;
constexpr int kClientStack = 5120;
constexpr int kClientStackTls = 8192;  // the handshake runs on this task
// esp-mqtt refuses a message that would push the outbox past its limit. Above
// the soft limit publish() refuses first and the caller retries, so the
// biggest document (plus its topic and header) always fits.
constexpr uint64_t kOutboxLimit = 8192;
constexpr int kOutboxSoftLimit =
    static_cast<int>(kOutboxLimit - kMaxDiscoveryPayload - 256);
static_assert(kOutboxSoftLimit > 0);

// esp-mqtt reports a socket that a restart's Wi-Fi stop kills under these.
constexpr const char* kTransportTags[] = {"transport_base", "mqtt_client",
                                          "esp-tls"};

// Zero-terminated copy for the C API; false if it does not fit.
template <size_t N>
bool to_cstr(std::string_view s, char (&out)[N]) {
  if (s.size() >= N) return false;
  std::memcpy(out, s.data(), s.size());
  out[s.size()] = '\0';
  return true;
}

void wipe(void* p, size_t n) {
  volatile unsigned char* v = static_cast<volatile unsigned char*>(p);
  for (size_t i = 0; i < n; ++i) v[i] = 0;
}

// What the broker's certificate is checked against: the stored CA, else the
// public CAs of the image if the build carries them. False = nothing.
bool set_verification(esp_mqtt_client_config_t& cfg, const char* ca) {
  cfg.broker.address.transport = MQTT_TRANSPORT_OVER_SSL;
  if (ca != nullptr) {
    cfg.broker.verification.certificate = ca;
    return true;
  }
#if CONFIG_MBEDTLS_CERTIFICATE_BUNDLE
  cfg.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
  return true;
#else
  return false;
#endif
}

// The running client and its generation: one client per firmware.
Client* g_client = nullptr;

void event_cb(void* arg, esp_event_base_t, int32_t id, void* data) {
  if (g_client == nullptr) return;
  g_client->on_event(static_cast<uint32_t>(reinterpret_cast<uintptr_t>(arg)),
                     id, data);
}

}  // namespace

// ---- owner task ------------------------------------------------------------

bool Client::start(const Connection& c, const Lwt& lwt) {
  if (client_ != nullptr) return true;
  char host[settings::kHostMax + 1], user[settings::kCredentialMax + 1],
      pass[settings::kCredentialMax + 1], id[settings::kHostnameMax + 1],
      topic[kMaxTopic + 1];
  if (!to_cstr(c.host.view(), host) || !to_cstr(c.user.view(), user) ||
      !to_cstr(c.password.view(), pass) || !to_cstr(c.client_id.view(), id) ||
      !to_cstr(lwt.topic, topic)) {
    ESP_LOGE(kTag, "connection parameters do not fit");
    return false;
  }

  esp_mqtt_client_config_t cfg = {};
  cfg.broker.address.hostname = host;
  cfg.broker.address.transport = MQTT_TRANSPORT_OVER_TCP;
  cfg.broker.address.port = c.port;
  cfg.credentials.client_id = id;
  if (user[0] != '\0') cfg.credentials.username = user;
  if (pass[0] != '\0') cfg.credentials.authentication.password = pass;
  cfg.session.last_will.topic = topic;
  cfg.session.last_will.msg = lwt.payload.data();
  cfg.session.last_will.msg_len = static_cast<int>(lwt.payload.size());
  cfg.session.last_will.qos = lwt.qos;
  cfg.session.last_will.retain = lwt.retain ? 1 : 0;
  cfg.session.keepalive = kKeepAliveS;
  cfg.session.protocol_ver = MQTT_PROTOCOL_V_3_1_1;
  cfg.network.reconnect_timeout_ms = kReconnectMs;
  cfg.network.timeout_ms = kNetworkTimeoutMs;
  cfg.task.stack_size = c.tls ? kClientStackTls : kClientStack;
  cfg.buffer.size = kClientBuffer;
  cfg.outbox.limit = kOutboxLimit;
  if (c.tls) {
    ca_ = ca::load();
    if (!set_verification(cfg, ca_.get())) {
      ESP_LOGE(kTag, "TLS: no CA certificate to check the broker against");
      wipe(pass, sizeof pass);
      wipe(user, sizeof user);
      return false;
    }
  }

  // New generation first: events of an older client become stale.
  const uint32_t gen = gen_.fetch_add(1) + 1;
  g_client = this;
  client_ = esp_mqtt_client_init(&cfg);
  wipe(pass, sizeof pass);  // esp-mqtt keeps its own copy
  wipe(user, sizeof user);
  if (client_ == nullptr) {
    ESP_LOGE(kTag, "esp_mqtt_client_init failed");
    ca_.reset();
    return false;
  }
  const esp_err_t reg = esp_mqtt_client_register_event(
      client_, static_cast<esp_mqtt_event_id_t>(ESP_EVENT_ANY_ID), &event_cb,
      reinterpret_cast<void*>(static_cast<uintptr_t>(gen)));
  if (reg != ESP_OK || esp_mqtt_client_start(client_) != ESP_OK) {
    ESP_LOGE(kTag, "esp-mqtt client not started");
    stop();
    return false;
  }
  ESP_LOGI(kTag, "client started (generation %u%s)",
           static_cast<unsigned>(gen), c.tls ? ", TLS" : "");
  return true;
}

void Client::stop() {
  if (client_ == nullptr) return;
  gen_.fetch_add(1);  // late events of this client are ignored
  esp_mqtt_client_stop(client_);
  esp_mqtt_client_destroy(client_);
  client_ = nullptr;
  ca_.reset();
  up_ = false;
  rx_cur_ = -1;
}

bool Client::publish(std::string_view topic, std::string_view payload,
                     uint8_t qos, bool retain) {
  if (client_ == nullptr || !up_) return false;
  if (esp_mqtt_client_get_outbox_size(client_) > kOutboxSoftLimit) return false;
  char t[kMaxTopic + 1];
  if (!to_cstr(topic, t)) return false;
  // len 0 would mean "strlen(data)": an empty payload passes "" instead.
  const char* data = payload.empty() ? "" : payload.data();
  const int id = esp_mqtt_client_enqueue(client_, t, data,
                                         static_cast<int>(payload.size()),
                                         qos, retain, true);
  return id >= 0;
}

bool Client::subscribe(std::string_view topic, uint8_t qos) {
  if (client_ == nullptr || !up_) return false;
  char t[kMaxTopic + 1];
  if (!to_cstr(topic, t)) return false;
  return esp_mqtt_client_subscribe_single(client_, t, qos) >= 0;
}

std::optional<bool> Client::link() const {
  const uint64_t w = link_word_.load();
  if (static_cast<uint32_t>(w >> 1) != gen_.load()) return std::nullopt;
  return (w & 1u) != 0;
}

void Client::release(unsigned slot) {
  rx_[slot % kRxSlots].clear();
  rx_busy_[slot % kRxSlots].store(false);
}

void Client::mute_transport_logs(bool mute) {
  static_assert(std::size(kTransportTags) == sizeof muted_levels_);
  if (mute == muted_) return;
  muted_ = mute;
  for (size_t i = 0; i < std::size(kTransportTags); ++i) {
    if (mute) {
      muted_levels_[i] =
          static_cast<uint8_t>(esp_log_level_get(kTransportTags[i]));
      esp_log_level_set(kTransportTags[i], ESP_LOG_NONE);
    } else {
      esp_log_level_set(kTransportTags[i],
                        static_cast<esp_log_level_t>(muted_levels_[i]));
    }
  }
}

// ---- esp-mqtt's task -------------------------------------------------------

void Client::on_event(uint32_t gen, int32_t id, void* data) {
  if (gen != gen_.load()) return;  // a client we already replaced
  const auto* ev = static_cast<const esp_mqtt_event_t*>(data);
  switch (id) {
    case MQTT_EVENT_CONNECTED:
    case MQTT_EVENT_DISCONNECTED: {
      const bool up = id == MQTT_EVENT_CONNECTED;
      link_word_.store((static_cast<uint64_t>(gen) << 1) | (up ? 1u : 0u));
      sink_.client_link(gen, up);
      break;
    }
    case MQTT_EVENT_DATA:
      on_data(ev);
      break;
    case MQTT_EVENT_ERROR:
      if (const auto* e = ev->error_handle; e != nullptr) {
        ESP_LOGW(kTag, "error type %d, refused %d, errno %d",
                 static_cast<int>(e->error_type),
                 static_cast<int>(e->connect_return_code),
                 e->esp_transport_sock_errno);
        // Flags: mbedTLS' MBEDTLS_X509_BADCERT_*, 8 = CA unknown, 4 = name.
        if (e->esp_tls_stack_err != 0 || e->esp_tls_cert_verify_flags != 0) {
          ESP_LOGW(kTag, "TLS error -0x%04x, certificate flags 0x%x",
                   static_cast<unsigned>(e->esp_tls_stack_err < 0
                                             ? -e->esp_tls_stack_err
                                             : e->esp_tls_stack_err),
                   static_cast<unsigned>(e->esp_tls_cert_verify_flags));
        }
      }
      break;
    default:
      break;
  }
}

void Client::on_data(const void* event) {
  const auto* ev = static_cast<const esp_mqtt_event_t*>(event);
  if (ev->data_len < 0 || ev->total_data_len < 0 ||
      ev->current_data_offset < 0) {
    rx_cur_ = -1;
    return;
  }
  const size_t off = static_cast<size_t>(ev->current_data_offset);
  if (off == 0) {
    rx_cur_ = -1;
    for (unsigned i = 0; i < kRxSlots; ++i) {
      if (!rx_busy_[i].load()) {
        rx_cur_ = static_cast<int>(i);
        break;
      }
    }
    if (rx_cur_ < 0) {
      rx_dropped_.fetch_add(1);
      return;
    }
  }
  if (rx_cur_ < 0) return;  // the rest of a message we dropped

  const std::string_view topic(
      ev->topic != nullptr ? ev->topic : "",
      ev->topic != nullptr && ev->topic_len > 0 ? ev->topic_len : 0);
  const std::string_view data(ev->data != nullptr ? ev->data : "",
                              ev->data != nullptr ? ev->data_len : 0);
  const int slot = rx_cur_;
  const auto r = rx_[slot].feed(off == 0 ? topic : std::string_view(), data,
                                off, static_cast<size_t>(ev->total_data_len),
                                ev->retain);
  if (r == RxAssembler::Result::Pending) return;
  rx_cur_ = -1;
  if (r == RxAssembler::Result::Dropped) return;

  rx_busy_[slot].store(true);
  if (!sink_.client_message(static_cast<unsigned>(slot))) {
    release(static_cast<unsigned>(slot));
    rx_dropped_.fetch_add(1);
  }
}

}  // namespace e4m::mqtt_link
