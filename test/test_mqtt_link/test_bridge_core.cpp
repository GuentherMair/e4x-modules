#include <unity.h>

#include <string>

#include "e4m/mqtt_link/bridge_core.hpp"
#include "e4m/mqtt_link/entities.hpp"
#include "e4m/mqtt_link/rx_assembler.hpp"
#include "e4m/mqtt_link/state_topic.hpp"
#include "e4m/product_events.hpp"
#include "link_suites.hpp"
#include "mqtt_recording_transport.hpp"

using namespace e4m;
using namespace e4m::mqtt_link;

namespace {

constexpr uint64_t kSec = 1000000;

struct DemoTopics : CoreTopics {
  Topic state, set, result;
  TopicError build(std::string_view tmpl, std::string_view host) {
    return build_all(tmpl, host, {{&state, "demo/state"},
                                  {&set, "demo/set"},
                                  {&result, "demo/result"}});
  }
};

class Catalog final : public IEntityCatalog {
 public:
  bool on = true;
  size_t count() const override { return 5; }
  bool enabled(size_t) const override { return on; }
  std::string_view component(size_t i) const override {
    return i < 4 ? kSysSensors[i].component : "button";
  }
  std::string_view object_id(size_t i) const override {
    return i < 4 ? kSysSensors[i].object_id : "reboot";
  }
  bool build(size_t i, const DiscoveryContext& c,
             json::Writer& w) const override {
    return i < 4 ? build_sensor(kSysSensors[i], c, w)
                 : build_reboot_button(c, w);
  }
};

// The smallest product: one state, one command at QoS 0, one followed topic.
class DemoBridge final : public BridgeCore {
 public:
  DemoBridge(ITransport& tx, ICoreSink& sink, ISysInfo& sys)
      : BridgeCore(tx, sink, sys, stats) {}
  ConfigStatus configure(const EngineConfig& cfg) {
    DemoTopics t;
    const ConfigStatus st = check(cfg, t.build(cfg.base_topic_template,
                                               cfg.hostname));
    if (fatal(st)) return st;
    topics = t;
    commit(cfg, t, false, false);
    cat.on = discovery_on();
    return st;
  }
  const IEntityCatalog& catalog() const override { return cat; }
  size_t commands(Sub* out) const override {
    out[0] = Sub{topics.set.view(), 0};
    return 1;
  }
  void on_command(size_t, std::string_view payload) override {
    if (payload == "bad") return reject_command("invalid");
    ids.push_back(accept_command());
  }
  std::string_view result_topic() const override {
    return topics.result.view();
  }
  size_t foreign(Sub* out) const override {
    out[0] = Sub{"other/state", 1};
    return 1;
  }
  void on_foreign(size_t, std::string_view p, bool retained) override {
    heard = std::string(p) + (retained ? " retained" : "");
  }
  bool send_product(uint64_t now) override {
    if (!state.due(now)) return true;
    if (!send_doc(topics.state, now, [&](json::Writer& w) {
          w.begin_object().key("speed").value(
              static_cast<uint64_t>(state.value().speed));
          w.end_object();
          return w.complete();
        })) {
      return false;
    }
    state.mark(now);
    return true;
  }
  uint64_t product_due_us() const override { return state.due_at(); }
  void reset_product() override { state.reset(); }
  void begin_product() override { state.begin(); }
  bool done(uint32_t id, bool ok, std::string_view why) {
    return finish_command(id, ok, why);
  }

  CoreStats stats;
  DemoTopics topics;
  Catalog cat;
  StateTopic<DemoState> state;
  std::vector<uint32_t> ids;
  std::string heard;
};

struct Rig {
  fakes::RecordingTransport tx;
  fakes::CoreSinkFake sink;
  fakes::SysInfoFake sys;
  DemoBridge b{tx, sink, sys};
  EngineConfig cfg;
  uint64_t now = 10 * kSec;

  Rig() {
    cfg.hostname = "demo-a1b2c3";
    cfg.node_id = "a1b2c3";
    cfg.fw_version = "1.0";
    TEST_ASSERT_TRUE(b.configure(cfg) == ConfigStatus::Ok);
  }
  void settle() {
    for (int i = 0; i < 50; ++i) b.tick(now);
  }
  void connect() {
    b.on_link(true);
    settle();
  }
  static std::string t(const char* suffix) {
    return std::string("demo/demo-a1b2c3/") + suffix;
  }
};

void test_connect_sequence() {
  Rig r;
  r.b.state.set(DemoState{Power::On, 2});
  r.connect();
  TEST_ASSERT_EQUAL_STRING(Rig::t("availability").c_str(),
                           r.tx.sent.front().topic.c_str());
  TEST_ASSERT_EQUAL_STRING("online", r.tx.sent.front().payload.c_str());
  TEST_ASSERT_TRUE(r.tx.sent.front().retain);
  // The product's command, sys/set, then the followed topic.
  TEST_ASSERT_EQUAL_UINT(3, r.tx.subs.size());
  TEST_ASSERT_EQUAL_STRING(Rig::t("demo/set").c_str(),
                           r.tx.subs[0].first.c_str());
  TEST_ASSERT_EQUAL_UINT8(0, r.tx.subs[0].second);
  TEST_ASSERT_EQUAL_STRING(Rig::t("sys/set").c_str(),
                           r.tx.subs[1].first.c_str());
  TEST_ASSERT_EQUAL_UINT8(1, r.tx.subs[1].second);
  TEST_ASSERT_EQUAL_STRING("other/state", r.tx.subs[2].first.c_str());
  TEST_ASSERT_TRUE(
      r.tx.last("homeassistant/button/a1b2c3/reboot/config").size() > 50);
  TEST_ASSERT_EQUAL_STRING("{\"speed\":2}",
                           r.tx.last(Rig::t("demo/state")).c_str());
  TEST_ASSERT_EQUAL_UINT(1, r.tx.count(Rig::t("sys/state")));
}

void test_retained_commands_are_never_acted_on() {
  Rig r;
  r.connect();
  r.b.on_message(Rig::t("demo/set"), "go", true);
  r.b.on_message(Rig::t("sys/set"), "{\"reboot\":true}", true);
  TEST_ASSERT_EQUAL_UINT(0, r.b.ids.size());
  TEST_ASSERT_EQUAL_UINT(0, r.sink.reboots);
  TEST_ASSERT_EQUAL_UINT32(2, r.b.stats.retained_ignored);
  r.b.on_message("other/state", "x", true);
  TEST_ASSERT_EQUAL_STRING("x retained", r.b.heard.c_str());
}

void test_one_result_per_command() {
  Rig r;
  r.connect();
  r.b.on_message(Rig::t("demo/set"), "go", false);
  TEST_ASSERT_EQUAL_UINT(1, r.b.ids.size());
  TEST_ASSERT_TRUE(r.b.ids[0] >= kMqttCmdIdBase);
  TEST_ASSERT_FALSE(r.b.done(41, true, ""));  // REST's
  TEST_ASSERT_TRUE(r.b.done(r.b.ids[0], false, "busy"));
  TEST_ASSERT_FALSE(r.b.done(r.b.ids[0], true, ""));  // answered already
  r.b.on_message(Rig::t("demo/set"), "bad", false);
  r.settle();
  TEST_ASSERT_EQUAL_UINT(2, r.tx.count(Rig::t("demo/result")));
  TEST_ASSERT_EQUAL_STRING(
      "{\"id\":2147483649,\"ok\":false,\"error\":\"invalid\"}",
      r.tx.last(Rig::t("demo/result")).c_str());
}

void test_sys_set() {
  Rig r;
  r.connect();
  r.b.on_message(Rig::t("sys/set"),
                 "{\"debug\":{\"mqtt_log\":true,\"frames\":false}}", false);
  TEST_ASSERT_TRUE(r.sink.mqtt_log == true && r.sink.trace == false);
  TEST_ASSERT_TRUE(r.b.debug_mqtt_log());
  r.b.on_debug_log("hello");
  TEST_ASSERT_EQUAL_STRING("hello", r.tx.last(Rig::t("debug/log")).c_str());
  r.b.on_message(Rig::t("sys/set"), "{\"reboot\":true}", false);
  TEST_ASSERT_EQUAL_UINT(1, r.sink.reboots);
  for (const char* bad : {"", "[]", "{}", "{\"reboot\":1}",
                          "{\"debug\":{\"frames\":1}}", "{\"other\":1}"}) {
    r.b.on_message(Rig::t("sys/set"), bad, false);
  }
  TEST_ASSERT_EQUAL_UINT32(6, r.b.stats.sys_set_rejected);
  TEST_ASSERT_EQUAL_UINT(1, r.sink.reboots);
}

void test_oversize_and_unknown_messages_are_counted() {
  Rig r;
  r.connect();
  r.b.on_message(Rig::t("demo/set"), std::string(kMaxCommandBytes + 1, 'x'),
                 false);
  r.b.on_message(Rig::t("nope"), "x", false);
  TEST_ASSERT_EQUAL_UINT(0, r.b.ids.size());
  TEST_ASSERT_EQUAL_UINT32(1, r.b.stats.oversize_dropped);
  TEST_ASSERT_EQUAL_UINT32(1, r.b.stats.unknown_topic);
  TEST_ASSERT_EQUAL_UINT32(1, r.b.take_oversize_notice(r.now));
  TEST_ASSERT_EQUAL_UINT32(0, r.b.take_oversize_notice(r.now));
}

void test_a_refusing_transport_is_retried_later() {
  Rig r;
  r.connect();
  r.b.state.set(DemoState{Power::On, 4});
  r.now += kSec;
  r.tx.accept = false;
  r.b.tick(r.now);
  TEST_ASSERT_EQUAL_UINT64(r.now + kRetryGapUs, r.b.next_due_us());
  r.tx.accept = true;
  r.b.tick(r.now + kRetryGapUs);
  TEST_ASSERT_EQUAL_STRING("{\"speed\":4}",
                           r.tx.last(Rig::t("demo/state")).c_str());
}

void test_state_gap_and_heartbeat() {
  Rig r;
  r.b.state.set(DemoState{});
  r.connect();
  const size_t n = r.tx.count(Rig::t("demo/state"));
  r.b.state.set(DemoState{Power::On, 1});
  r.b.tick(r.now + kStateMinGapUs - 1);
  TEST_ASSERT_EQUAL_UINT(n, r.tx.count(Rig::t("demo/state")));
  r.b.tick(r.now + kStateMinGapUs);
  TEST_ASSERT_EQUAL_UINT(n + 1, r.tx.count(Rig::t("demo/state")));
  r.b.tick(r.now + kStateMinGapUs + kHeartbeatUs);
  TEST_ASSERT_EQUAL_UINT(n + 2, r.tx.count(Rig::t("demo/state")));
}

void test_a_planned_reboot_says_offline_and_then_nothing() {
  Rig r;
  r.b.state.set(DemoState{});
  r.connect();
  r.b.on_rebooting();
  r.settle();
  const size_t n = r.tx.sent.size();
  TEST_ASSERT_EQUAL_STRING("offline", r.tx.sent.back().payload.c_str());
  r.b.on_message(Rig::t("demo/set"), "go", false);
  r.settle();
  TEST_ASSERT_EQUAL_UINT(n, r.tx.sent.size());
  TEST_ASSERT_EQUAL_UINT(0, r.b.ids.size());
  r.b.on_reboot_cancelled();
  r.settle();
  TEST_ASSERT_EQUAL_STRING("online",
                           r.tx.last(Rig::t("availability")).c_str());
}

void test_configuration_changes() {
  Rig r;
  r.connect();
  r.cfg.hostname = "bad host";
  TEST_ASSERT_TRUE(r.b.configure(r.cfg) == ConfigStatus::BadHostname);
  TEST_ASSERT_FALSE(r.b.reconnect_required());
  r.cfg.hostname = "demo-a1b2c3";
  r.cfg.discovery_prefix = "a/";
  TEST_ASSERT_TRUE(r.b.configure(r.cfg) == ConfigStatus::BadDiscoveryPrefix);
  TEST_ASSERT_FALSE(r.b.cat.on);
  r.cfg.hostname = "renamed";
  r.b.configure(r.cfg);
  TEST_ASSERT_TRUE(r.b.reconnect_required());
  TEST_ASSERT_TRUE(r.b.lwt().topic == "demo/renamed/availability");
  r.b.on_link(false);
  TEST_ASSERT_FALSE(r.b.reconnect_required());
}

}  // namespace

void run_bridge_core_tests() {
  RUN_TEST(test_connect_sequence);
  RUN_TEST(test_retained_commands_are_never_acted_on);
  RUN_TEST(test_one_result_per_command);
  RUN_TEST(test_sys_set);
  RUN_TEST(test_oversize_and_unknown_messages_are_counted);
  RUN_TEST(test_a_refusing_transport_is_retried_later);
  RUN_TEST(test_state_gap_and_heartbeat);
  RUN_TEST(test_a_planned_reboot_says_offline_and_then_nothing);
  RUN_TEST(test_configuration_changes);
}
