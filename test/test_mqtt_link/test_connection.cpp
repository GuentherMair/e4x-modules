#include <unity.h>

#include <string>

#include "e4m/mqtt_link/connection.hpp"
#include "link_suites.hpp"

using namespace e4m;
using namespace e4m::mqtt_link;

namespace {

settings::MqttSettings broker() {
  settings::MqttSettings m;
  m.host.set("broker.lan");
  m.port = 8883;
  m.user.set("u");
  m.password.set("secret");
  return m;
}

void test_without_a_host_no_connection_is_wanted() {
  TEST_ASSERT_FALSE(
      make_connection(settings::MqttSettings{}, "unit-1", 0).wanted());
  TEST_ASSERT_TRUE(make_connection(broker(), "unit-1", 0).wanted());
}

void test_only_what_the_connection_uses_restarts_it() {
  const settings::MqttSettings m = broker();
  const Connection a = make_connection(m, "unit-1", 0);
  settings::MqttSettings topic = m;
  topic.base_topic.set("other");
  topic.discovery = false;
  TEST_ASSERT_TRUE(a == make_connection(topic, "unit-1", 0));
  settings::MqttSettings pw = m;
  pw.password.set("secreT");
  TEST_ASSERT_TRUE(a != make_connection(pw, "unit-1", 0));
  settings::MqttSettings port = m;
  port.port = 1883;
  TEST_ASSERT_TRUE(a != make_connection(port, "unit-1", 0));
  TEST_ASSERT_TRUE(a != make_connection(m, "renamed", 0));
}

void test_switching_tls_restarts_the_connection() {
  settings::MqttSettings m = broker();
  const Connection plain = make_connection(m, "unit-1", 7);
  m.tls = true;
  const Connection tls = make_connection(m, "unit-1", 7);
  TEST_ASSERT_FALSE(plain.tls);
  TEST_ASSERT_TRUE(tls.tls);
  TEST_ASSERT_TRUE(plain != tls);
}

void test_a_new_certificate_matters_only_with_tls() {
  settings::MqttSettings m = broker();
  TEST_ASSERT_TRUE(make_connection(m, "h", 1) == make_connection(m, "h", 2));
  m.tls = true;
  TEST_ASSERT_TRUE(make_connection(m, "h", 1) != make_connection(m, "h", 2));
  TEST_ASSERT_TRUE(make_connection(m, "h", 1) != make_connection(m, "h", 0));
}

void test_wipe_clears_the_credentials() {
  Connection c = make_connection(broker(), "unit-1", 0);
  c.wipe();
  TEST_ASSERT_TRUE(c.user.view().empty());
  TEST_ASSERT_TRUE(c.password.view().empty());
}

void test_node_id_is_the_tail_of_the_mac() {
  const net::Mac mac = {0x24, 0x6F, 0x28, 0xAB, 0xCD, 0x0E};
  TEST_ASSERT_TRUE(node_id(mac).view() == "abcd0e");
}

void test_engine_config_follows_the_settings() {
  settings::MqttSettings m = broker();
  m.base_topic.set("home/{host}/x");
  m.discovery_prefix.set("ha");
  m.discovery = false;
  const std::string fw(50, 'v');
  EngineConfigBuilder b;
  const DeviceFacts facts{{0x24, 0x6F, 0x28, 0xAB, 0xCD, 0x0E}, fw};
  const EngineConfig& c = b.build(m, "attic", facts);
  TEST_ASSERT_TRUE(c.hostname == "attic");
  TEST_ASSERT_TRUE(c.base_topic_template == "home/{host}/x");
  TEST_ASSERT_TRUE(c.discovery_prefix == "ha");
  TEST_ASSERT_FALSE(c.discovery);
  TEST_ASSERT_TRUE(c.node_id == "abcd0e");
  TEST_ASSERT_EQUAL_UINT(32, c.fw_version.size());
  // Without a stored name the device uses its own.
  TEST_ASSERT_TRUE(b.build(m, "", facts).hostname == "demo-abcd0e");
}

}  // namespace

void run_connection_tests() {
  RUN_TEST(test_engine_config_follows_the_settings);
  RUN_TEST(test_without_a_host_no_connection_is_wanted);
  RUN_TEST(test_only_what_the_connection_uses_restarts_it);
  RUN_TEST(test_switching_tls_restarts_the_connection);
  RUN_TEST(test_a_new_certificate_matters_only_with_tls);
  RUN_TEST(test_wipe_clears_the_credentials);
  RUN_TEST(test_node_id_is_the_tail_of_the_mac);
}
