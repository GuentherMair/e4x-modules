#include <unity.h>

#include <array>
#include <string>
#include <string_view>

#include "e4m/mqtt_link/rx_assembler.hpp"
#include "link_suites.hpp"

using namespace e4m;
using namespace e4m::mqtt_link;
using Result = RxAssembler::Result;

namespace {

void check_sv(std::string_view expected, std::string_view actual) {
  TEST_ASSERT_EQUAL_UINT32(expected.size(), actual.size());
  if (!expected.empty()) {
    TEST_ASSERT_EQUAL_STRING_LEN(expected.data(), actual.data(),
                                 expected.size());
  }
}

void test_single_fragment_message() {
  RxAssembler a;
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(Result::Complete),
      static_cast<int>(a.feed("e4m/x/hvac/set", "{\"power\":\"on\"}", 0, 14,
                              false)));
  check_sv("e4m/x/hvac/set", a.topic());
  check_sv("{\"power\":\"on\"}", a.payload());
  TEST_ASSERT_FALSE(a.retained());
  TEST_ASSERT_FALSE(a.active());
}

void test_empty_payload_completes_immediately() {
  RxAssembler a;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Result::Complete),
                        static_cast<int>(a.feed("t", "", 0, 0, true)));
  TEST_ASSERT_EQUAL_UINT32(0, a.payload().size());
  TEST_ASSERT_TRUE(a.retained());
}

void test_fragments_are_joined() {
  RxAssembler a;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Result::Pending),
                        static_cast<int>(a.feed("topic", "abc", 0, 9, false)));
  TEST_ASSERT_TRUE(a.active());
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Result::Pending),
                        static_cast<int>(a.feed("", "def", 3, 9, false)));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Result::Complete),
                        static_cast<int>(a.feed("", "ghi", 6, 9, false)));
  check_sv("topic", a.topic());
  check_sv("abcdefghi", a.payload());
}

void test_payload_with_nul_bytes_is_kept() {
  RxAssembler a;
  const std::string p("a\0b", 3);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Result::Complete),
                        static_cast<int>(a.feed("t", p, 0, 3, false)));
  check_sv(p, a.payload());
}

void test_oversize_keeps_marker_length() {
  RxAssembler a;
  const size_t total = 5000;
  const std::string chunk(1000, 'x');
  Result r = Result::Pending;
  for (size_t off = 0; off < total; off += chunk.size()) {
    r = a.feed(off == 0 ? "t" : "", chunk, off, total, false);
  }
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Result::Complete),
                        static_cast<int>(r));
  // 513 bytes: one over the command limit, so Bridge counts and drops it.
  TEST_ASSERT_EQUAL_UINT32(kMaxCommandBytes + 1, a.payload().size());
}

void test_exact_limit_is_not_marked_oversize() {
  RxAssembler a;
  const std::string p(kMaxCommandBytes, 'y');
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(Result::Complete),
      static_cast<int>(a.feed("t", p, 0, p.size(), false)));
  TEST_ASSERT_EQUAL_UINT32(kMaxCommandBytes, a.payload().size());
  RxAssembler b;
  const std::string q(kMaxCommandBytes + 1, 'y');
  TEST_ASSERT_EQUAL_INT(
      static_cast<int>(Result::Complete),
      static_cast<int>(b.feed("t", q, 0, q.size(), false)));
  TEST_ASSERT_EQUAL_UINT32(kMaxCommandBytes + 1, b.payload().size());
}

void test_continuation_without_start_is_dropped() {
  RxAssembler a;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Result::Dropped),
                        static_cast<int>(a.feed("", "abc", 3, 9, false)));
  TEST_ASSERT_FALSE(a.active());
}

void test_gap_is_dropped() {
  RxAssembler a;
  a.feed("t", "abc", 0, 9, false);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Result::Dropped),
                        static_cast<int>(a.feed("", "ghi", 6, 9, false)));
  TEST_ASSERT_FALSE(a.active());
  // Next message starts clean.
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Result::Complete),
                        static_cast<int>(a.feed("u", "z", 0, 1, false)));
  check_sv("u", a.topic());
  check_sv("z", a.payload());
}

void test_new_first_fragment_discards_incomplete_message() {
  RxAssembler a;
  a.feed("old", "abc", 0, 9, true);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Result::Complete),
                        static_cast<int>(a.feed("new", "q", 0, 1, false)));
  check_sv("new", a.topic());
  check_sv("q", a.payload());
  TEST_ASSERT_FALSE(a.retained());
}

void test_data_beyond_total_is_dropped() {
  RxAssembler a;
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Result::Dropped),
                        static_cast<int>(a.feed("t", "abcd", 0, 3, false)));
  a.feed("t", "ab", 0, 4, false);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Result::Dropped),
                        static_cast<int>(a.feed("", "cde", 2, 4, false)));
}

void test_topic_boundary() {
  RxAssembler a;
  const std::string ok(kMaxTopic, 't');
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Result::Complete),
                        static_cast<int>(a.feed(ok, "x", 0, 1, false)));
  check_sv(ok, a.topic());
  const std::string too_long(kMaxTopic + 1, 't');
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Result::Dropped),
                        static_cast<int>(a.feed(too_long, "x", 0, 1, false)));
}

void test_too_long_topic_is_dropped_only_at_the_end() {
  RxAssembler a;
  const std::string too_long(kMaxTopic + 1, 't');
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Result::Pending),
                        static_cast<int>(a.feed(too_long, "ab", 0, 4, false)));
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Result::Dropped),
                        static_cast<int>(a.feed("", "cd", 2, 4, false)));
}

}  // namespace

void run_rx_tests() {
  RUN_TEST(test_single_fragment_message);
  RUN_TEST(test_empty_payload_completes_immediately);
  RUN_TEST(test_fragments_are_joined);
  RUN_TEST(test_payload_with_nul_bytes_is_kept);
  RUN_TEST(test_oversize_keeps_marker_length);
  RUN_TEST(test_exact_limit_is_not_marked_oversize);
  RUN_TEST(test_continuation_without_start_is_dropped);
  RUN_TEST(test_gap_is_dropped);
  RUN_TEST(test_new_first_fragment_discards_incomplete_message);
  RUN_TEST(test_data_beyond_total_is_dropped);
  RUN_TEST(test_topic_boundary);
  RUN_TEST(test_too_long_topic_is_dropped_only_at_the_end);
}
