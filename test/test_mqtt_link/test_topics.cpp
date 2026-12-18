#include <unity.h>

#include <string>
#include <string_view>

#include "e4m/mqtt_link/topic.hpp"
#include "link_suites.hpp"

using namespace e4m::mqtt_link;
using namespace std::literals;

namespace {

struct Topics {
  FixedText<kMaxBase> base;
  TopicError build(std::string_view tmpl, std::string_view host) {
    return expand_base(tmpl, host, base);
  }
};

void test_placeholder_forms() {
  Topics t;
  TEST_ASSERT_EQUAL(TopicError::None, t.build("plain", "x"));
  TEST_ASSERT_EQUAL_STRING("plain", t.base.c_str());
  TEST_ASSERT_EQUAL(TopicError::None, t.build("{host}", "abc"));
  TEST_ASSERT_EQUAL_STRING("abc", t.base.c_str());
  TEST_ASSERT_EQUAL(TopicError::None, t.build("{host}/{host}", "abc"));
  TEST_ASSERT_EQUAL_STRING("abc/abc", t.base.c_str());
  TEST_ASSERT_EQUAL(TopicError::None, t.build("a/b/c/{host}/d", "h1"));
  TEST_ASSERT_EQUAL_STRING("a/b/c/h1/d", t.base.c_str());
}

struct BadTemplate {
  const char* tmpl;
  TopicError expect;
};

void test_hostile_templates_are_rejected() {
  const BadTemplate bad[] = {
      {"", TopicError::Empty},
      {"/dev/{host}", TopicError::BadSlash},
      {"dev/{host}/", TopicError::BadSlash},
      {"/", TopicError::BadSlash},
      {"dev//{host}", TopicError::BadSlash},
      {"dev/+/x", TopicError::BadChar},
      {"dev/#", TopicError::BadChar},
      {"#", TopicError::BadChar},
      {"$SYS/{host}", TopicError::BadChar},
      {"dev/$x", TopicError::BadChar},
      {"dev/{host", TopicError::BadPlaceholder},
      {"dev/{hos}", TopicError::BadPlaceholder},
      {"dev/{HOST}", TopicError::BadPlaceholder},
      {"dev/{{host}}", TopicError::BadPlaceholder},
      {"dev/{host}}", TopicError::BadChar},
      {"dev/}", TopicError::BadChar},
      {"dev/{}", TopicError::BadPlaceholder},
      {"dev/a b", TopicError::BadChar},
      {"dev/\tx", TopicError::BadChar},
      {"dev/\x7f", TopicError::BadChar},
      {"dev/\xC3\xA9", TopicError::BadChar},
  };
  for (const BadTemplate& b : bad) {
    Topics t;
    TEST_ASSERT_EQUAL_MESSAGE(b.expect, t.build(b.tmpl, "unit-x"), b.tmpl);
    TEST_ASSERT_TRUE(t.base.empty());
  }
}

void test_embedded_nul_in_template_is_rejected() {
  Topics t;
  TEST_ASSERT_EQUAL(TopicError::BadChar, t.build("dev/\0x"sv, "h"));
  TEST_ASSERT_TRUE(t.base.empty());
}

void test_template_length_boundaries() {
  Topics t;
  std::string ok(64, 'a');
  TEST_ASSERT_EQUAL(TopicError::None, t.build(ok, "h"));
  TEST_ASSERT_EQUAL(64, t.base.size());
  std::string over(65, 'a');
  TEST_ASSERT_EQUAL(TopicError::TooLong, t.build(over, "h"));
}

void test_expansion_over_bound_is_rejected() {
  Topics t;
  // 9 x {host} = 62 chars, expands to 9 x 32 + 8, far over kMaxBase.
  std::string tmpl;
  for (int i = 0; i < 9; ++i) tmpl += (i ? "/{host}" : "{host}");
  TEST_ASSERT_TRUE(tmpl.size() <= kMaxBaseTemplate);
  std::string host(32, 'h');
  TEST_ASSERT_EQUAL(TopicError::TooLong, t.build(tmpl, host));
  TEST_ASSERT_TRUE(t.base.empty());
}

void test_expansion_at_bound() {
  Topics t;
  // {host}x3 with 31 chars: 3*31 + 2 = 95 <= 96.
  std::string host(31, 'h');
  TEST_ASSERT_EQUAL(TopicError::None, t.build("{host}/{host}/{host}", host));
  TEST_ASSERT_EQUAL(95, t.base.size());
  // one char more per host: 3*32 + 2 = 98 > 96.
  std::string host32(32, 'h');
  TEST_ASSERT_EQUAL(TopicError::TooLong,
                    t.build("{host}/{host}/{host}", host32));
}

void test_longest_base_still_fits_every_topic() {
  Topics t;
  std::string host(32, 'h');
  // 96 chars: 'a/' * 32 + host -> exactly kMaxBase
  std::string tmpl = std::string(64 - 6, 'a') + "{host}";  // 58 + 6 = 64
  TEST_ASSERT_EQUAL(TopicError::None, t.build(tmpl, host));
  TEST_ASSERT_EQUAL(58 + 32, t.base.size());
  TEST_ASSERT_EQUAL_STRING((t.base.view().data()), t.base.c_str());
  FixedText<kMaxTopic> topic;
  TEST_ASSERT_TRUE(join_topic(t.base.view(), "availability", topic));
  TEST_ASSERT_FALSE(join_topic(t.base.view(), std::string(70, 'x'), topic));
  TEST_ASSERT_TRUE(topic.empty());
}

void test_hostname_rules() {
  Topics t;
  const char* bad[] = {"",       "-a",     "a-",       "a b", "a/b", "a+b",
                       "a#b",    "a{b}",   "ab\xC3\xA9", "a_b", "a.b"};
  for (const char* h : bad) {
    TEST_ASSERT_EQUAL_MESSAGE(TopicError::BadHostname, t.build("dev/{host}", h),
                              h);
  }
  TEST_ASSERT_EQUAL(TopicError::BadHostname,
                    t.build("dev/{host}", std::string(33, 'a')));
  TEST_ASSERT_EQUAL(TopicError::None, t.build("dev/{host}", std::string(32, 'a')));
  TEST_ASSERT_EQUAL(TopicError::None, t.build("dev/{host}", "a"));
  TEST_ASSERT_EQUAL(TopicError::None, t.build("dev/{host}", "A-1-z"));
  // A hostname cannot smuggle extra levels or wildcards into a template.
  TEST_ASSERT_EQUAL(TopicError::BadHostname, t.build("dev/{host}", "x/y"));
}

void test_hostname_checked_even_without_placeholder() {
  Topics t;
  TEST_ASSERT_EQUAL(TopicError::BadHostname, t.build("fixed", "bad host"));
}

void test_fixed_text_bounds() {
  FixedText<4> f;
  TEST_ASSERT_TRUE(f.assign("abcd"));
  TEST_ASSERT_EQUAL_STRING("abcd", f.c_str());
  TEST_ASSERT_FALSE(f.append("e"));
  TEST_ASSERT_TRUE(f.empty());
  TEST_ASSERT_FALSE(f.assign("abcde"));
  TEST_ASSERT_TRUE(f.empty());
  TEST_ASSERT_TRUE(f.assign(""));
}

void test_check_topic_path_boundaries() {
  TEST_ASSERT_EQUAL(TopicError::None, check_topic_path("a", 1));
  TEST_ASSERT_EQUAL(TopicError::TooLong, check_topic_path("ab", 1));
  TEST_ASSERT_EQUAL(TopicError::Empty, check_topic_path("", 5));
  TEST_ASSERT_EQUAL(TopicError::None, check_topic_path("homeassistant", 32));
  TEST_ASSERT_EQUAL(TopicError::BadSlash, check_topic_path("a/", 5));
}

}  // namespace

void run_topic_tests() {
  RUN_TEST(test_placeholder_forms);
  RUN_TEST(test_hostile_templates_are_rejected);
  RUN_TEST(test_embedded_nul_in_template_is_rejected);
  RUN_TEST(test_template_length_boundaries);
  RUN_TEST(test_expansion_over_bound_is_rejected);
  RUN_TEST(test_expansion_at_bound);
  RUN_TEST(test_longest_base_still_fits_every_topic);
  RUN_TEST(test_hostname_rules);
  RUN_TEST(test_hostname_checked_even_without_placeholder);
  RUN_TEST(test_fixed_text_bounds);
  RUN_TEST(test_check_topic_path_boundaries);
}
