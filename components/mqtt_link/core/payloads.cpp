#include "e4m/mqtt_link/payloads.hpp"

#include <cstring>

#include "e4m/mqtt_link/rx_assembler.hpp"
#include "e4m/product.hpp"

namespace e4m::mqtt_link {
namespace {

using json::Writer;

// A valid command has few tokens; the rest of the pool is slack for ignored
// unknown keys.
using Doc = json::BasicDocument<32>;
constexpr json::ParseLimits kLimits{32, 4, kMaxCommandBytes};

}  // namespace

size_t format_ip4(uint32_t ip4, char (&out)[16]) {
  uint8_t b[4];
  std::memcpy(b, &ip4, sizeof b);
  size_t n = 0;
  for (int i = 0; i < 4; ++i) {
    if (i > 0) out[n++] = '.';
    const unsigned v = b[i];
    if (v >= 100) out[n++] = static_cast<char>('0' + v / 100);
    if (v >= 10) out[n++] = static_cast<char>('0' + (v / 10) % 10);
    out[n++] = static_cast<char>('0' + v % 10);
  }
  out[n] = '\0';
  return n;
}

bool write_sys_state(Writer& w, const SysStateView& v) {
  w.begin_object();
  if (!v.fw.empty()) w.key("fw").value(v.fw);
  if (v.ip4) {
    char ip[16];
    const size_t n = format_ip4(*v.ip4, ip);
    w.key("ip").value(std::string_view(ip, n));
  }
  if (v.rssi) w.key("rssi").value(static_cast<int64_t>(*v.rssi));
  w.key("uptime_s").value(v.uptime_s);
  w.key("heap_free").value(static_cast<uint64_t>(v.heap_free));
  if (!v.reset.empty()) w.key("reset").value(v.reset);
  w.end_object();
  return w.complete();
}

bool write_result(Writer& w, const ResultView& v) {
  w.begin_object().key("id").value(static_cast<uint64_t>(v.id));
  w.key("ok").value(v.ok);
  if (!v.ok) w.key("error").value(v.error);
  w.end_object();
  return w.complete();
}

SysSetParse parse_sys_set(std::string_view payload) {
  SysSetParse out;
  Doc doc;
  if (!doc.parse(payload, kLimits).ok()) {
    out.error = CmdParseError::Json;
    return out;
  }
  const json::Value root = doc.root();
  if (!root.is_object()) {
    out.error = CmdParseError::Invalid;
    return out;
  }

  bool reboot = false;
  std::optional<bool> mqtt_log;
  std::optional<bool> trace;
  bool bad = false;
  bool any = false;

  const json::Value rb = root.get("reboot");
  if (rb.valid()) {
    any = true;
    if (const std::optional<bool> b = rb.as_bool()) {
      reboot = *b;
    } else {
      bad = true;
    }
  }
  const json::Value dbg = root.get("debug");
  if (dbg.valid()) {
    any = true;
    if (!dbg.is_object()) {
      bad = true;
    } else {
      auto flag = [&bad](const json::Value& v, std::optional<bool>& dst) {
        if (!v.valid()) return;
        dst = v.as_bool();
        bad = bad || !dst;
      };
      flag(dbg.get("mqtt_log"), mqtt_log);
      flag(dbg.get(product::kTraceName), trace);
    }
  }

  if (bad || !any) {
    out.error = CmdParseError::Invalid;
    return out;
  }
  out.reboot = reboot;
  out.mqtt_log = mqtt_log;
  out.trace = trace;
  return out;
}

}  // namespace e4m::mqtt_link
