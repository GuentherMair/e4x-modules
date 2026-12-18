#pragma once

#include <cstdint>

#include "e4m/mqtt_link/throttle.hpp"

namespace e4m::mqtt_link {

constexpr uint64_t kStateMinGapUs = 500ull * 1000;     // between two states
constexpr uint64_t kHeartbeatUs = 60ull * 1000000ull;  // each state topic

// When to publish a retained state document: a change after a short gap, the
// same value again as a heartbeat. The newest value wins.
template <class T>
class StateTopic {
 public:
  // False when nothing changed.
  bool set(const T& v) {
    if (have_ && v == value_) return false;
    have_ = true;
    value_ = v;
    dirty_ = true;
    return true;
  }
  bool have() const { return have_; }
  const T& value() const { return value_; }

  void reset() {  // the link changed
    dirty_ = false;
    gap_.reset();
    beat_.reset();
  }
  void begin() { dirty_ = have_; }  // connected: publish once
  bool due(uint64_t now) const {
    if (!have_) return false;
    return dirty_ ? gap_.ready(now) : beat_.ready(now);
  }
  uint64_t due_at() const {
    if (!have_) return UINT64_MAX;
    return dirty_ ? gap_.ready_at() : beat_.ready_at();
  }
  void mark(uint64_t now) {  // published
    dirty_ = false;
    gap_.mark(now);
    beat_.mark(now);
  }

 private:
  bool have_ = false;
  bool dirty_ = false;
  T value_{};
  Throttle gap_{kStateMinGapUs};
  Throttle beat_{kHeartbeatUs};
};

}  // namespace e4m::mqtt_link
