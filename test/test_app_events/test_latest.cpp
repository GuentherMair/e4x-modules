#include <unity.h>

#include <cstdint>
#include <cstring>

#include "e4m/bus.hpp"
#include "e4m/bus_latest.hpp"
#include "e4m/events.hpp"

namespace {

using e4m::bus::Base;
using e4m::bus::LatestStore;

struct CountLock {
  int depth = 0;
  int entered = 0;
  int max_depth = 0;
  void enter() {
    ++entered;
    if (++depth > max_depth) max_depth = depth;
  }
  void exit() { --depth; }
};

using Store = LatestStore<CountLock>;
using W = Store::Write;

constexpr int32_t kState = static_cast<int32_t>(e4m::DemoEvent::State);
constexpr int32_t kRssi = static_cast<int32_t>(e4m::NetEvent::Rssi);

// `speed` tells the values apart; the other fields stay at their defaults.
e4m::DemoStateEvt state(uint8_t speed) {
  e4m::DemoStateEvt e{};
  e.state.power = e4m::Power::On;
  e.state.speed = speed;
  return e;
}

W write(Store& s, const e4m::DemoStateEvt& e) {
  return s.write(Base::Product0, kState, &e, sizeof e);
}

e4m::DemoStateEvt read_state(Store& s) {
  e4m::DemoStateEvt out{};
  size_t n = 0;
  TEST_ASSERT_TRUE(s.take(Base::Product0, kState, &out, n));
  TEST_ASSERT_EQUAL_UINT32(sizeof out, n);
  return out;
}

int as_int(W w) { return static_cast<int>(w); }

}  // namespace

void test_latest_table_lists_exactly_the_two_value_events() {
  using namespace e4m::bus;
  TEST_ASSERT_EQUAL_UINT32(2, kLatestCount);
  TEST_ASSERT_TRUE(latest_index(Base::Product0, kState) >= 0);
  TEST_ASSERT_TRUE(latest_index(Base::Net, kRssi) >= 0);
}

void test_latest_table_leaves_commands_links_and_one_shots_alone() {
  using namespace e4m::bus;
  const struct {
    Base base;
    int32_t id;
  } never[] = {
      {Base::Product1, static_cast<int32_t>(e4m::CmdEvent::DemoSet)},
      {Base::Product0, static_cast<int32_t>(e4m::DemoEvent::CmdResult)},
      {Base::Product0, static_cast<int32_t>(e4m::DemoEvent::Frame)},
      {Base::Net, static_cast<int32_t>(e4m::NetEvent::StaUp)},
      {Base::Net, static_cast<int32_t>(e4m::NetEvent::StaDown)},
      {Base::Net, static_cast<int32_t>(e4m::NetEvent::ApUp)},
      {Base::Net, static_cast<int32_t>(e4m::NetEvent::ApDown)},
      {Base::Sys, static_cast<int32_t>(e4m::SysEvent::BootDone)},
      {Base::Sys, static_cast<int32_t>(e4m::SysEvent::ConfigChanged)},
      {Base::Sys, static_cast<int32_t>(e4m::SysEvent::OtaStateChanged)},
      {Base::Mqtt, static_cast<int32_t>(e4m::MqttEvent::Link)},
      {Base::Ui, static_cast<int32_t>(e4m::UiEvent::BtnSetup)},
      {Base::Ui, static_cast<int32_t>(e4m::UiEvent::BtnReset)},
  };
  for (const auto& n : never) {
    TEST_ASSERT_EQUAL_INT(-1, latest_index(n.base, n.id));
  }
  // The same id number under another base is another event.
  TEST_ASSERT_EQUAL_INT(-1, latest_index(Base::Product1, kState));
  TEST_ASSERT_EQUAL_INT(-1, latest_index(Base::Product0, 99));
  TEST_ASSERT_EQUAL_INT(-1, latest_index(Base::Product0, -1));
}

void test_latest_slot_sizes_are_the_payload_sizes() {
  using namespace e4m::bus;
  TEST_ASSERT_EQUAL_UINT32(sizeof(e4m::DemoStateEvt),
                           latest_size(Base::Product0, kState));
  TEST_ASSERT_EQUAL_UINT32(sizeof(e4m::NetRssi),
                           latest_size(Base::Net, kRssi));
  TEST_ASSERT_EQUAL_UINT32(0, latest_size(Base::Product1, 0));
}

void test_latest_write_while_idle_asks_for_a_post() {
  CountLock lock;
  Store s(lock);
  TEST_ASSERT_EQUAL_INT(as_int(W::PostNeeded), as_int(write(s, state(1))));
  TEST_ASSERT_EQUAL_UINT32(0, s.coalesced());
}

void test_latest_write_while_pending_is_absorbed_and_counted() {
  CountLock lock;
  Store s(lock);
  write(s, state(1));
  TEST_ASSERT_EQUAL_INT(as_int(W::Absorbed), as_int(write(s, state(2))));
  TEST_ASSERT_EQUAL_INT(as_int(W::Absorbed), as_int(write(s, state(3))));
  TEST_ASSERT_EQUAL_UINT32(2, s.coalesced());
}

void test_latest_reader_sees_the_last_value_written() {
  CountLock lock;
  Store s(lock);
  write(s, state(1));
  write(s, state(2));
  write(s, state(4));
  TEST_ASSERT_EQUAL_UINT8(4, read_state(s).state.speed);
}

void test_latest_failed_post_resets_the_flag_so_the_next_write_posts() {
  CountLock lock;
  Store s(lock);
  TEST_ASSERT_EQUAL_INT(as_int(W::PostNeeded), as_int(write(s, state(1))));
  s.clear_pending(Base::Product0, kState);
  TEST_ASSERT_EQUAL_INT(as_int(W::PostNeeded), as_int(write(s, state(2))));
  TEST_ASSERT_EQUAL_UINT32(0, s.coalesced());
  TEST_ASSERT_EQUAL_UINT8(2, read_state(s).state.speed);
}

// The loop dequeues a notification for a base nobody listens to yet: no
// subscriber calls take(), yet later values must still be queued.
void test_latest_a_dequeued_notification_with_no_subscriber_does_not_stick() {
  CountLock lock;
  Store s(lock);
  TEST_ASSERT_EQUAL_INT(as_int(W::PostNeeded), as_int(write(s, state(1))));
  s.clear_pending(Base::Product0, kState);
  TEST_ASSERT_EQUAL_INT(as_int(W::PostNeeded), as_int(write(s, state(2))));
  // A late subscriber's first delivery is the newest value.
  TEST_ASSERT_EQUAL_UINT8(2, read_state(s).state.speed);
}

void test_latest_clear_pending_ignores_normal_ids() {
  CountLock lock;
  Store s(lock);
  write(s, state(1));
  s.clear_pending(Base::Product1, 0);
  s.clear_pending(Base::Product1, kState);
  TEST_ASSERT_EQUAL_INT(as_int(W::Absorbed), as_int(write(s, state(2))));
}

void test_latest_a_dispatch_reopens_the_slot_for_a_new_post() {
  CountLock lock;
  Store s(lock);
  write(s, state(1));
  read_state(s);
  TEST_ASSERT_EQUAL_INT(as_int(W::PostNeeded), as_int(write(s, state(2))));
}

// Two subscribers, a write between their calls: the value is not lost.
void test_latest_write_between_two_subscribers_is_posted_again() {
  CountLock lock;
  Store s(lock);
  write(s, state(1));
  TEST_ASSERT_EQUAL_UINT8(1, read_state(s).state.speed);
  TEST_ASSERT_EQUAL_INT(as_int(W::PostNeeded), as_int(write(s, state(3))));
  // The second subscriber of the first notification may already see it.
  TEST_ASSERT_EQUAL_UINT8(3, read_state(s).state.speed);
  // The second notification delivers the same value again, never an older.
  TEST_ASSERT_EQUAL_UINT8(3, read_state(s).state.speed);
  TEST_ASSERT_EQUAL_INT(as_int(W::PostNeeded), as_int(write(s, state(4))));
}

void test_latest_wrong_size_is_rejected_and_changes_nothing() {
  CountLock lock;
  Store s(lock);
  write(s, state(2));
  const e4m::DemoStateEvt big[2] = {state(1), state(3)};
  TEST_ASSERT_EQUAL_INT(
      as_int(W::BadSize),
      as_int(s.write(Base::Product0, kState, big, sizeof big)));
  TEST_ASSERT_EQUAL_INT(
      as_int(W::BadSize),
      as_int(s.write(Base::Product0, kState, big, sizeof(big[0]) - 1)));
  TEST_ASSERT_EQUAL_INT(
      as_int(W::BadSize),
      as_int(s.write(Base::Product0, kState, nullptr, 0)));
  TEST_ASSERT_EQUAL_UINT32(0, s.coalesced());
  TEST_ASSERT_EQUAL_UINT8(2, read_state(s).state.speed);
}

void test_latest_bad_size_does_not_set_the_pending_flag() {
  CountLock lock;
  Store s(lock);
  const uint8_t junk[3] = {1, 2, 3};
  TEST_ASSERT_EQUAL_INT(as_int(W::BadSize),
                        as_int(s.write(Base::Product0, kState, junk, 3)));
  TEST_ASSERT_EQUAL_INT(as_int(W::PostNeeded), as_int(write(s, state(1))));
}

void test_latest_other_ids_are_not_touched() {
  CountLock lock;
  Store s(lock);
  const e4m::DemoCmdResult r{1, e4m::CmdResult::Applied, e4m::CmdReason::None};
  TEST_ASSERT_EQUAL_INT(
      as_int(W::NotLatest),
      as_int(s.write(Base::Product0,
                     static_cast<int32_t>(e4m::DemoEvent::CmdResult), &r,
                     sizeof r)));
  TEST_ASSERT_EQUAL_INT(as_int(W::NotLatest),
                        as_int(s.write(Base::Sys, 0, nullptr, 0)));
  size_t n = 7;
  uint8_t out[8] = {};
  TEST_ASSERT_FALSE(s.take(
      Base::Product0, static_cast<int32_t>(e4m::DemoEvent::CmdResult), out, n));
  TEST_ASSERT_EQUAL_UINT32(7, n);
  TEST_ASSERT_EQUAL_UINT32(0, s.coalesced());
  TEST_ASSERT_EQUAL_INT(0, lock.entered);
}

void test_latest_each_id_has_its_own_slot_and_flag() {
  CountLock lock;
  Store s(lock);
  const e4m::NetRssi rssi{-61};
  TEST_ASSERT_EQUAL_INT(as_int(W::PostNeeded), as_int(write(s, state(2))));
  TEST_ASSERT_EQUAL_INT(
      as_int(W::PostNeeded),
      as_int(s.write(Base::Net, kRssi, &rssi, sizeof rssi)));
  e4m::NetRssi got_rssi{};
  size_t n = 0;
  TEST_ASSERT_TRUE(s.take(Base::Net, kRssi, &got_rssi, n));
  TEST_ASSERT_EQUAL_UINT32(1, n);
  TEST_ASSERT_EQUAL_INT8(-61, got_rssi.rssi);
  TEST_ASSERT_EQUAL_UINT8(2, read_state(s).state.speed);
}

void test_latest_state_round_trip_keeps_every_byte() {
  CountLock lock;
  Store s(lock);
  e4m::DemoStateEvt in{};
  std::memset(static_cast<void*>(&in), 0xA5, sizeof in);
  s.write(Base::Product0, kState, &in, sizeof in);
  e4m::DemoStateEvt out{};
  size_t n = 0;
  TEST_ASSERT_TRUE(s.take(Base::Product0, kState, &out, n));
  TEST_ASSERT_EQUAL_UINT32(sizeof in, n);
  TEST_ASSERT_EQUAL_MEMORY(&in, &out, sizeof in);
}

void test_latest_lock_is_balanced_and_never_nested() {
  CountLock lock;
  Store s(lock);
  write(s, state(1));
  write(s, state(2));
  s.clear_pending(Base::Product0, kState);
  read_state(s);
  const uint8_t junk[2] = {1, 2};
  s.write(Base::Product0, kState, junk, 2);
  s.write(Base::Product1, 0, junk, 2);
  TEST_ASSERT_EQUAL_INT(0, lock.depth);
  TEST_ASSERT_EQUAL_INT(1, lock.max_depth);
  TEST_ASSERT_TRUE(lock.entered > 0);
}

void test_latest_take_before_any_write_hands_out_a_zeroed_slot() {
  CountLock lock;
  Store s(lock);
  e4m::DemoStateEvt out = state(3);
  size_t n = 0;
  TEST_ASSERT_TRUE(s.take(Base::Product0, kState, &out, n));
  TEST_ASSERT_EQUAL_UINT32(sizeof out, n);
  TEST_ASSERT_EQUAL_UINT8(0, out.state.speed);
  TEST_ASSERT_EQUAL_UINT8(0, static_cast<uint8_t>(out.state.power));
}
