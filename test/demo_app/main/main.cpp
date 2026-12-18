#include <atomic>

#include "e4m/api/platform_state.hpp"
#include "e4m/api/start.hpp"
#include "e4m/auth/start.hpp"
#include "e4m/bus.hpp"
#include "e4m/logbus/start.hpp"
#include "e4m/mqtt_link/bridge_task.hpp"
#include "e4m/net/start.hpp"
#include "e4m/ota/start.hpp"
#include "e4m/settings/start.hpp"
#include "e4m/status_led/start.hpp"
#include "e4m/system/start.hpp"
#include "e4m/ui_button/start.hpp"
#include "esp_log.h"

namespace {

using namespace e4m;

// The smallest product: a state, no routes, no entities.
class DemoApi final : public api::IProductApi {
  api::RouteGroup routes() override { return {nullptr, 0, nullptr}; }
  void write_state(json::Writer& w) override {
    w.key("demo").begin_object().key("speed").value(speed.load()).end_object();
  }
  void publish(api::SseHub& hub, uint32_t) override {
    api::publish_json(hub, "demo", [this](json::Writer& w) {
      w.begin_object().key("speed").value(speed.load()).end_object();
    });
  }
  bool subscribe() override { return true; }

  std::atomic<uint32_t> speed{0};
};

class DemoCatalog final : public mqtt_link::IEntityCatalog {
  size_t count() const override { return 0; }
  bool enabled(size_t) const override { return false; }
  std::string_view component(size_t) const override { return {}; }
  std::string_view object_id(size_t) const override { return {}; }
  bool build(size_t, const mqtt_link::DiscoveryContext&,
             json::Writer&) const override {
    return false;
  }
};

struct DemoTopics : mqtt_link::CoreTopics {
  mqtt_link::TopicError build(std::string_view t, std::string_view h) {
    return build_all(t, h, {});
  }
};

class DemoBridge final : public mqtt_link::BridgeCore {
 public:
  using BridgeCore::BridgeCore;
  mqtt_link::ConfigStatus configure(const mqtt_link::EngineConfig& cfg) {
    DemoTopics t;
    const auto st =
        check(cfg, t.build(cfg.base_topic_template, cfg.hostname));
    if (!fatal(st)) commit(cfg, t, false, false);
    return st;
  }

 private:
  const mqtt_link::IEntityCatalog& catalog() const override { return cat_; }
  size_t commands(Sub*) const override { return 0; }
  void on_command(size_t, std::string_view) override {}
  std::string_view result_topic() const override { return {}; }
  bool send_product(uint64_t) override { return true; }
  uint64_t product_due_us() const override { return UINT64_MAX; }
  void reset_product() override {}
  void begin_product() override {}
  DemoCatalog cat_;
};

class DemoMqtt final : public mqtt_link::BridgeTask {
  mqtt_link::BridgeCore& bridge() override { return bridge_; }
  mqtt_link::ConfigStatus configure(
      const settings::Settings& s,
      const mqtt_link::DeviceFacts& facts) override {
    return bridge_.configure(
        builder_.build(s.mqtt(), s.net().hostname.view(), facts));
  }
  bool subscribe() override { return true; }
  void on_item(uint8_t, const void*) override {}

  mqtt_link::CoreStats stats_;
  mqtt_link::EngineConfigBuilder builder_;
  DemoBridge bridge_{client(), *this, *this, stats_};
};

void start_web(settings::Settings* cfg, const net::SettingsGuard& guard) {
  static auth::SessionTable sessions(auth::random());
  static auth::LoginGuard login_guard;
  static DemoApi product;
  api::Deps d;
  d.settings = cfg;
  d.guard = guard;
  d.net = net::control();
  d.sessions = &sessions;
  d.login_guard = &login_guard;
  d.crypto = &auth::crypto();
  d.random = &auth::random();
  d.product = &product;
  api::start(d);
}

}  // namespace

// TEST ONLY: the start order of a firmware.
extern "C" void app_main() {
  logbus::start();
  bus::init();
  const bool safe = system::begin_boot() == system::BootMode::Safe;
  system::start();
  ui_button::start();
  settings::Settings* cfg =
      settings::start(safe ? settings::StartMode::VolatileDefaults
                           : settings::StartMode::Persistent);
  ota::start();
  status_led::start({});
  status_led::set_product_link(true);
  uint8_t token[4];
  auth::random().fill(token, sizeof token);
  ESP_LOGI("demo", "chip id %u, random %02x", ota::chip_id(), token[0]);
  if (cfg != nullptr) {
    net::Deps deps;
    deps.settings = cfg;
    deps.guard = net::default_settings_guard();
    start_web(cfg, deps.guard);
    static DemoMqtt mqtt;
    mqtt_link::Deps link;
    link.settings = cfg;
    link.guard = deps.guard;
    mqtt.start(link);
    net::start(deps);
  }
  bus::post(SysEvent::BootDone, bus::kCriticalWaitMs);
  system::boot_done();
}
