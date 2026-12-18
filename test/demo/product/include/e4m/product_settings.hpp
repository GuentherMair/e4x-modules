#pragma once

#include "e4m/settings/codec_io.hpp"
#include "e4m/settings/settings.hpp"

// TEST ONLY: one product group next to the platform's.
namespace e4m::settings {

struct DemoSettings {
  bool enabled = false;
  uint8_t level = 1;  // 1..4
  friend bool operator==(const DemoSettings& a, const DemoSettings& b) {
    return a.enabled == b.enabled && a.level == b.level;
  }
};
struct DemoPatchCfg {
  std::optional<bool> enabled;
  std::optional<int32_t> level;
};

struct DemoCodec {
  using Value = DemoSettings;
  using Patch = DemoPatchCfg;
  using Public = DemoSettings;
  static constexpr ConfigGroup kGroup = product_group(0);
  static constexpr const char* kKey = "demo";
  static constexpr uint8_t kVersion = 1;
  static constexpr size_t kMaxPayload = 4;

  static Value defaults(const DeviceContext&) { return {}; }
  static void validate(const Value&, const Patch& p, Errors& errs) {
    if (p.level && (*p.level < 1 || *p.level > 4)) {
      errs.add("level", ErrorCode::Range);
    }
  }
  static Value apply(const Value& cur, const Patch& p) {
    Value v = cur;
    if (p.enabled) v.enabled = *p.enabled;
    if (p.level) v.level = static_cast<uint8_t>(*p.level);
    return v;
  }
  static size_t serialize(const Value& v, uint8_t* out, size_t cap) {
    Writer w(out, cap);
    w.boolean(v.enabled);
    w.u8(v.level);
    return w.size();
  }
  static bool deserialize(uint8_t, const uint8_t* p, size_t n, Value& out) {
    Reader r(p, n);
    Value v;
    if (!(r.boolean(v.enabled) && r.u8(v.level)) || !r.finished()) return false;
    if (v.level < 1 || v.level > 4) return false;
    out = v;
    return true;
  }
  static Public public_view(const Value& v) { return v; }
};

class Settings : public PlatformSettings<DemoCodec> {
 public:
  using PlatformSettings<DemoCodec>::PlatformSettings;
  const DemoSettings& demo() const { return get<DemoCodec>(); }
};

}  // namespace e4m::settings
