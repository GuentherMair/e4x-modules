#pragma once

// TEST ONLY. A small settings group with the shape of a real product group
// (numbers with ranges, a cross-field rule, a version byte, a stored layout),
// used to exercise the generic engine (GroupStore, blobs, robustness) without
// tying those tests to any firmware's own groups.

#include <cstddef>
#include <cstdint>
#include <optional>

#include "e4m/settings/codec_io.hpp"
#include "e4m/settings/device_context.hpp"
#include "e4m/settings/result.hpp"
#include "e4m/types.hpp"

namespace e4m::settings {

enum class Step : uint8_t { Whole = 0, Half = 1 };

struct SampleSettings {
  bool display_f = false;
  uint8_t min_c = 16;
  uint8_t max_c = 31;
  Step step = Step::Whole;
  bool heat_supported = true;
  bool led_enabled = true;
  uint16_t remote_temp_timeout_s = 300;

  friend bool operator==(const SampleSettings& a, const SampleSettings& b) {
    return a.display_f == b.display_f && a.min_c == b.min_c &&
           a.max_c == b.max_c && a.step == b.step &&
           a.heat_supported == b.heat_supported &&
           a.led_enabled == b.led_enabled &&
           a.remote_temp_timeout_s == b.remote_temp_timeout_s;
  }
};

// Absent = keep. Numbers are wide so out-of-range input stays representable.
struct SamplePatch {
  std::optional<bool> display_f;
  std::optional<int32_t> min_c;
  std::optional<int32_t> max_c;
  std::optional<float> step;  // 1 or 0.5
  std::optional<bool> heat_supported;
  std::optional<bool> led_enabled;
  std::optional<int32_t> remote_temp_timeout_s;
};

using SamplePublic = SampleSettings;  // no secrets in this group
inline SamplePublic public_view(const SampleSettings& v) { return v; }

struct SampleCodec {
  using Value = SampleSettings;
  using Patch = SamplePatch;
  using Public = SamplePublic;
  static constexpr ConfigGroup kGroup = ConfigGroup::Mqtt;  // any id will do
  static constexpr const char* kKey = "unit";
  static constexpr uint8_t kVersion = 1;
  static constexpr size_t kMaxPayload = 8;

  static Value defaults(const DeviceContext&);
  static void validate(const Value& current, const Patch& patch, Errors& errs);
  static Value apply(const Value& current, const Patch& patch);
  static size_t serialize(const Value& v, uint8_t* out, size_t cap);
  static bool deserialize(uint8_t version, const uint8_t* p, size_t n,
                          Value& out);
  static Public public_view(const Value& v) { return v; }
};


namespace sample_detail {

constexpr int32_t kTempMin = 16;
constexpr int32_t kTempMax = 31;
constexpr int32_t kTimeoutMin = 30;
constexpr int32_t kTimeoutMax = 3600;

inline bool in(int32_t v, int32_t lo, int32_t hi) { return v >= lo && v <= hi; }

// Full-value view of a stored/merged value, so load and update share rules.
inline SamplePatch to_patch(const SampleSettings& v) {
  SamplePatch p;
  p.display_f = v.display_f;
  p.min_c = v.min_c;
  p.max_c = v.max_c;
  p.step = v.step == Step::Half ? 0.5f : 1.0f;
  p.heat_supported = v.heat_supported;
  p.led_enabled = v.led_enabled;
  p.remote_temp_timeout_s = v.remote_temp_timeout_s;
  return p;
}

}  // namespace sample_detail

inline SampleSettings SampleCodec::defaults(const DeviceContext&) {
  return SampleSettings{};
}

inline void SampleCodec::validate(const Value& current, const Patch& p,
                                  Errors& errs) {
  using namespace sample_detail;
  const bool min_ok = !p.min_c || in(*p.min_c, kTempMin, kTempMax);
  const bool max_ok = !p.max_c || in(*p.max_c, kTempMin, kTempMax);
  if (!min_ok) errs.add("min_c", ErrorCode::Range);
  if (!max_ok) errs.add("max_c", ErrorCode::Range);
  if (p.step && !(*p.step == 1.0f || *p.step == 0.5f)) {
    errs.add("step", ErrorCode::Range);
  }
  if (p.remote_temp_timeout_s &&
      !in(*p.remote_temp_timeout_s, kTimeoutMin, kTimeoutMax)) {
    errs.add("remote_temp_timeout_s", ErrorCode::Range);
  }
  if (min_ok && max_ok) {
    const int32_t lo = p.min_c ? *p.min_c : current.min_c;
    const int32_t hi = p.max_c ? *p.max_c : current.max_c;
    if (hi < lo) errs.add(p.max_c ? "max_c" : "min_c", ErrorCode::Cross);
  }
}

inline SampleSettings SampleCodec::apply(const Value& current,
                                         const Patch& p) {
  Value v = current;
  if (p.display_f) v.display_f = *p.display_f;
  if (p.min_c) v.min_c = static_cast<uint8_t>(*p.min_c);
  if (p.max_c) v.max_c = static_cast<uint8_t>(*p.max_c);
  if (p.step) v.step = *p.step == 0.5f ? Step::Half : Step::Whole;
  if (p.heat_supported) v.heat_supported = *p.heat_supported;
  if (p.led_enabled) v.led_enabled = *p.led_enabled;
  if (p.remote_temp_timeout_s) {
    v.remote_temp_timeout_s = static_cast<uint16_t>(*p.remote_temp_timeout_s);
  }
  return v;
}

inline size_t SampleCodec::serialize(const Value& v, uint8_t* out,
                                     size_t cap) {
  Writer w(out, cap);
  w.boolean(v.display_f);
  w.u8(v.min_c);
  w.u8(v.max_c);
  w.u8(static_cast<uint8_t>(v.step));
  w.boolean(v.heat_supported);
  w.boolean(v.led_enabled);
  w.u16(v.remote_temp_timeout_s);
  return w.size();
}

inline bool SampleCodec::deserialize(uint8_t, const uint8_t* p, size_t n,
                                     Value& out) {
  using namespace sample_detail;
  Reader r(p, n);
  Value v;
  uint8_t step = 0;
  if (!(r.boolean(v.display_f) && r.u8(v.min_c) && r.u8(v.max_c) &&
        r.u8(step) && r.boolean(v.heat_supported) && r.boolean(v.led_enabled) &&
        r.u16(v.remote_temp_timeout_s)) ||
      !r.finished() || step > 1) {
    return false;
  }
  v.step = static_cast<Step>(step);
  Errors errs;
  validate(v, to_patch(v), errs);
  if (!errs.empty()) return false;
  out = v;
  return true;
}

}  // namespace e4m::settings
