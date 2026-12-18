#include <unity.h>

#include <string>

#include "e4m/mqtt_link/pem.hpp"
#include "link_suites.hpp"

using e4m::mqtt_link::is_certificate_pem;
using e4m::mqtt_link::kMaxCaPem;

namespace {

const std::string kB = "-----BEGIN CERTIFICATE-----";
const std::string kE = "-----END CERTIFICATE-----";
const std::string kOne = kB + "\nMIIBszCCAVmgAwIB\nAgIUQ0==\n" + kE + "\n";

void test_whole_certificates_are_accepted() {
  TEST_ASSERT_TRUE(is_certificate_pem(kOne));
  TEST_ASSERT_TRUE(is_certificate_pem(kOne + kOne));
  TEST_ASSERT_TRUE(is_certificate_pem("\r\n" + kB + "\r\nAAAA\r\n" + kE));
}

void test_anything_else_is_refused() {
  const std::string key =
      "-----BEGIN PRIVATE KEY-----\nAAAA\n-----END PRIVATE KEY-----\n";
  const std::string bad[] = {
      "",
      " \n",
      "broker.lan",
      key,
      kOne + key,                      // a bundle with the private key
      kB + "\nAAAA\n",                 // cut off
      kOne.substr(0, kOne.size() - 3),
      kB + "\n" + kE,                  // empty
      kB + "\nAAA\n" + kE,             // not a multiple of four
      kB + "\nAA*A\n" + kE,
      kB + std::string("\nAA\0A\n", 6) + kE,
      kOne + "x",
  };
  for (const std::string& b : bad) {
    TEST_ASSERT_FALSE_MESSAGE(is_certificate_pem(b), b.c_str());
  }
}

void test_length_limit() {
  const auto sized = [](size_t total) {
    const size_t body = total - kB.size() - kE.size();
    return kB + std::string(body / 4 * 4, 'A') + std::string(body % 4, '\n') +
           kE;
  };
  TEST_ASSERT_EQUAL_UINT(kMaxCaPem, sized(kMaxCaPem).size());
  TEST_ASSERT_TRUE(is_certificate_pem(sized(kMaxCaPem)));
  TEST_ASSERT_FALSE(is_certificate_pem(sized(kMaxCaPem + 1)));
}

}  // namespace

void run_pem_tests() {
  RUN_TEST(test_whole_certificates_are_accepted);
  RUN_TEST(test_anything_else_is_refused);
  RUN_TEST(test_length_limit);
}
