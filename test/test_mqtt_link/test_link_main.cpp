#include <unity.h>

#include "e4m/json/json.hpp"
#include "e4m/net/naming.hpp"
#include "e4m/settings/settings.hpp"
#include "link_suites.hpp"

void setUp() {}
void tearDown() {}

int main() {
  UNITY_BEGIN();
  run_topic_tests();
  run_rx_tests();
  run_connection_tests();
  run_pem_tests();
  run_bridge_core_tests();
  return UNITY_END();
}
