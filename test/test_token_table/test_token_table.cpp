#include <unity.h>

#include <array>
#include <string_view>

#include "e4m/token_table.hpp"

void setUp() {}
void tearDown() {}

namespace {

enum class Color : unsigned char { None, Red, Blue };
constexpr std::array<std::string_view, 3> kColor = {"", "red", "blue"};

static_assert(e4m::token_of(kColor, Color::Red) == "red");
static_assert(*e4m::parse_token<Color>(kColor, "blue") == Color::Blue);

void test_every_value_round_trips() {
  for (Color c : {Color::Red, Color::Blue}) {
    const auto back = e4m::parse_token<Color>(kColor, e4m::token_of(kColor, c));
    TEST_ASSERT_TRUE(back.has_value());
    TEST_ASSERT_TRUE(*back == c);
  }
}

void test_case_is_ignored() {
  for (std::string_view s : {"RED", "Red", "rEd"}) {
    const auto c = e4m::parse_token<Color>(kColor, s);
    TEST_ASSERT_TRUE(c.has_value());
    TEST_ASSERT_TRUE(*c == Color::Red);
  }
}

void test_a_value_outside_the_enum_has_no_token() {
  TEST_ASSERT_TRUE(e4m::token_of(kColor, static_cast<Color>(3)).empty());
  TEST_ASSERT_TRUE(e4m::token_of(kColor, static_cast<Color>(255)).empty());
}

void test_anything_else_is_refused() {
  const std::string_view bad[] = {
      "", " red", "red ", "re", "redd", "green",
      std::string_view("red\0", 4), std::string_view("re\xE4", 3)};
  for (std::string_view s : bad) {
    TEST_ASSERT_FALSE(e4m::parse_token<Color>(kColor, s).has_value());
  }
}

}  // namespace

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_every_value_round_trips);
  RUN_TEST(test_case_is_ignored);
  RUN_TEST(test_a_value_outside_the_enum_has_no_token);
  RUN_TEST(test_anything_else_is_refused);
  return UNITY_END();
}
