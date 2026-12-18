#include <unity.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "e4m/settings/blob.hpp"
#include "e4m/settings/group_auth.hpp"
#include "e4m/settings/group_mqtt.hpp"
#include "e4m/settings/group_net.hpp"
#include "e4m/settings/group_store.hpp"
#include "e4m/types.hpp"
#include "settings_fake_sink.hpp"
#include "settings_fake_store.hpp"

using namespace e4m::settings;
using e4m::fakes::FakeStore;
using e4m::fakes::RecordingSink;

namespace {

const DeviceContext kCtx{{0x24, 0x0A, 0xC4, 0x0A, 0xF1, 0xB2}};

template <class C>
Errors errs_of(const typename C::Value& cur, const typename C::Patch& p) {
  Errors e;
  C::validate(cur, p, e);
  return e;
}

template <class C>
Errors errs_of(const typename C::Patch& p) {
  return errs_of<C>(C::defaults(kCtx), p);
}

void expect_ok(const Errors& e, const char* what) {
  char msg[96];
  std::snprintf(msg, sizeof msg, "%s: expected ok, got %zu error(s)", what,
                e.size());
  TEST_ASSERT_TRUE_MESSAGE(e.empty(), msg);
}

void expect_one(const Errors& e, const char* field, ErrorCode code,
                const char* what) {
  char msg[96];
  std::snprintf(msg, sizeof msg, "%s: expected exactly %s/%s (got %zu)", what,
                field, to_string(code), e.size());
  TEST_ASSERT_TRUE_MESSAGE(e.size() == 1 && e.has(field, code), msg);
}

std::string rep(size_t n, char c = 'a') { return std::string(n, c); }

// Integer field: below/above the range is Range, the bounds themselves pass.
template <class C, class Mk>
void int_bounds(const char* field, int32_t lo, int32_t hi, Mk mk) {
  expect_ok(errs_of<C>(mk(lo)), field);
  expect_ok(errs_of<C>(mk(hi)), field);
  for (int32_t bad : {lo - 1, hi + 1, std::numeric_limits<int32_t>::min(),
                      std::numeric_limits<int32_t>::max(), hi + 65536,
                      lo + 65536, hi + 256}) {
    expect_one(errs_of<C>(mk(bad)), field, ErrorCode::Range, field);
  }
}

bool contains_bytes(const void* obj, size_t n, std::string_view needle) {
  const char* p = static_cast<const char*>(obj);
  for (size_t i = 0; i + needle.size() <= n; ++i) {
    if (std::memcmp(p + i, needle.data(), needle.size()) == 0) return true;
  }
  return false;
}

struct Rig {
  FakeStore store;
  RecordingSink sink;
};

std::vector<uint8_t> sealed_blob(std::vector<uint8_t> body) {
  const size_t n = body.size();
  body.resize(n + 4);
  seal_blob(body.data(), n, body.size());
  return body;
}

}  // namespace

// ----------------------------------------------------------------- net -----

static void test_net_defaults_use_the_mac() {
  const NetSettings d = NetCodec::defaults(kCtx);
  TEST_ASSERT_EQUAL_STRING("demo-0af1b2", d.hostname.c_str());
  TEST_ASSERT_TRUE(d.ssid.empty());
  TEST_ASSERT_TRUE(d.psk.empty());
  TEST_ASSERT_EQUAL_STRING("pool.ntp.org", d.ntp_server.c_str());
}

static void test_net_time_zone_defaults_and_bounds() {
  const NetSettings d = NetCodec::defaults(kCtx);
  TEST_ASSERT_EQUAL_INT16(0, d.tz_offset_min);
  TEST_ASSERT_EQUAL_UINT8(0, d.tz_dst);
  for (int32_t ok : {-720, -345, -15, 0, 15, 60, 345, 765, 840}) {
    NetPatch p;
    p.tz_offset_min = ok;
    expect_ok(errs_of<NetCodec>(p), "offset ok");
  }
  for (int32_t bad : {-736, -735, 841, 855, std::numeric_limits<int32_t>::min(),
                      std::numeric_limits<int32_t>::max()}) {
    NetPatch p;
    p.tz_offset_min = bad;
    expect_one(errs_of<NetCodec>(p), "tz_offset_min", ErrorCode::Range,
               "offset range");
  }
  for (int32_t off_grid : {-719, -1, 1, 10, 59, 61, 839}) {
    NetPatch p;
    p.tz_offset_min = off_grid;
    expect_one(errs_of<NetCodec>(p), "tz_offset_min", ErrorCode::Format,
               "offset step");
  }
  int_bounds<NetCodec>("tz_dst", 0, 4, [](int32_t v) {
    NetPatch p;
    p.tz_dst = v;
    return p;
  });
}

static void test_net_time_zone_round_trip_and_public_view() {
  Rig r;
  GroupStore<NetCodec> g(r.store, &r.sink, kCtx);
  g.load();
  NetPatch p;
  p.tz_offset_min = -345;
  p.tz_dst = 2;
  TEST_ASSERT_TRUE(g.update(p).ok());
  GroupStore<NetCodec> again(r.store, &r.sink, kCtx);
  TEST_ASSERT_TRUE(again.load() == LoadStatus::Ok);
  TEST_ASSERT_TRUE(again.get() == g.get());
  TEST_ASSERT_EQUAL_INT16(-345, again.get().tz_offset_min);
  TEST_ASSERT_EQUAL_UINT8(2, again.get().tz_dst);
  const NetPublic v = public_view(again.get());
  TEST_ASSERT_EQUAL_INT16(-345, v.tz_offset_min);
  TEST_ASSERT_EQUAL_UINT8(2, v.tz_dst);
}

// What the version 1 firmware wrote: no time zone.
static void test_net_version_1_blobs_load_with_utc() {
  const std::vector<uint8_t> v1 = {1,   2,   'h', '1', 4,   'h', 'o', 'm', 'e',
                                   0,   12,  'p', 'o', 'o', 'l', '.', 'n', 't',
                                   'p', '.', 'o', 'r', 'g'};
  Rig r;
  r.store.put_raw("net", sealed_blob(v1));
  GroupStore<NetCodec> g(r.store, &r.sink, kCtx);
  TEST_ASSERT_TRUE(g.load() == LoadStatus::Ok);
  TEST_ASSERT_EQUAL_UINT(0, r.store.write_attempts());
  TEST_ASSERT_EQUAL_STRING("h1", g.get().hostname.c_str());
  TEST_ASSERT_EQUAL_STRING("home", g.get().ssid.c_str());
  TEST_ASSERT_EQUAL_STRING("pool.ntp.org", g.get().ntp_server.c_str());
  TEST_ASSERT_EQUAL_INT16(0, g.get().tz_offset_min);
  TEST_ASSERT_EQUAL_UINT8(0, g.get().tz_dst);
  NetPatch p;
  p.tz_offset_min = 60;
  TEST_ASSERT_TRUE(g.update(p).changed);
  TEST_ASSERT_EQUAL_UINT8(4, r.store.raw("net")[0]);
  GroupStore<NetCodec> again(r.store, &r.sink, kCtx);
  TEST_ASSERT_TRUE(again.load() == LoadStatus::Ok);
  TEST_ASSERT_EQUAL_STRING("home", again.get().ssid.c_str());
  TEST_ASSERT_EQUAL_INT16(60, again.get().tz_offset_min);
}

static void test_net_malformed_version_2_blobs_fall_back() {
  const std::vector<uint8_t> v2 = {2,   2,   'h', '1', 0, 0, 0, 0x3C, 0, 1};
  Rig r;
  r.store.put_raw("net", sealed_blob(v2));
  GroupStore<NetCodec> ok(r.store, &r.sink, kCtx);
  TEST_ASSERT_TRUE(ok.load() == LoadStatus::Ok);
  TEST_ASSERT_EQUAL_INT16(60, ok.get().tz_offset_min);
  TEST_ASSERT_EQUAL_UINT8(1, ok.get().tz_dst);
  struct Row {
    const char* what;
    std::vector<uint8_t> body;
  };
  std::vector<Row> rows;
  std::vector<uint8_t> b = v2;
  b[7] = 0x3D;  // 61 minutes
  rows.push_back({"offset off the grid", b});
  b = v2;
  b[9] = 5;
  rows.push_back({"dst 5", b});
  rows.push_back({"v1 payload tagged v2", {2, 2, 'h', '1', 0, 0, 0}});
  rows.push_back({"truncated", {v2.begin(), v2.end() - 1}});
  b = v2;
  b.push_back(0);
  rows.push_back({"trailing byte", b});
  for (const Row& row : rows) {
    r.store.put_raw("net", sealed_blob(row.body));
    GroupStore<NetCodec> g(r.store, &r.sink, kCtx);
    TEST_ASSERT_TRUE_MESSAGE(g.load() == LoadStatus::BadPayload, row.what);
    TEST_ASSERT_EQUAL_INT16(0, g.get().tz_offset_min);
  }
}

static void test_net_public_state_is_off_by_default_and_round_trips() {
  TEST_ASSERT_FALSE(NetCodec::defaults(kCtx).public_state);
  Rig r;
  GroupStore<NetCodec> g(r.store, &r.sink, kCtx);
  g.load();
  TEST_ASSERT_FALSE(public_view(g.get()).public_state);
  NetPatch p;
  p.public_state = true;
  expect_ok(errs_of<NetCodec>(p), "public_state");
  TEST_ASSERT_TRUE(g.update(p).changed);
  TEST_ASSERT_FALSE_MESSAGE(g.update(p).changed, "same value, no write");
  GroupStore<NetCodec> again(r.store, &r.sink, kCtx);
  TEST_ASSERT_TRUE(again.load() == LoadStatus::Ok);
  TEST_ASSERT_TRUE(again.get().public_state);
  TEST_ASSERT_TRUE(public_view(again.get()).public_state);
  p.public_state = false;
  TEST_ASSERT_TRUE(again.update(p).changed);
  TEST_ASSERT_FALSE(again.get().public_state);
  // Only the switch changes: nothing else is touched.
  TEST_ASSERT_EQUAL_STRING("pool.ntp.org", again.get().ntp_server.c_str());
}

// What the version 2 firmware wrote: no public_state. The switch stays off.
static void test_net_version_2_blobs_load_with_the_switch_off() {
  const std::vector<uint8_t> v2 = {2, 2, 'h', '1', 0, 0, 0, 0x3C, 0, 1};
  Rig r;
  r.store.put_raw("net", sealed_blob(v2));
  GroupStore<NetCodec> g(r.store, &r.sink, kCtx);
  TEST_ASSERT_TRUE(g.load() == LoadStatus::Ok);
  TEST_ASSERT_EQUAL_UINT(0, r.store.write_attempts());
  TEST_ASSERT_EQUAL_INT16(60, g.get().tz_offset_min);
  TEST_ASSERT_EQUAL_UINT8(1, g.get().tz_dst);
  TEST_ASSERT_FALSE(g.get().public_state);
}

static void test_net_malformed_version_3_blobs_fall_back() {
  const std::vector<uint8_t> v3 = {3, 2, 'h', '1', 0, 0, 0, 0x3C, 0, 1, 1};
  Rig r;
  r.store.put_raw("net", sealed_blob(v3));
  GroupStore<NetCodec> ok(r.store, &r.sink, kCtx);
  TEST_ASSERT_TRUE(ok.load() == LoadStatus::Ok);
  TEST_ASSERT_TRUE(ok.get().public_state);
  std::vector<std::pair<const char*, std::vector<uint8_t>>> rows;
  std::vector<uint8_t> b = v3;
  b.back() = 2;
  rows.push_back({"switch is not 0 or 1", b});
  rows.push_back({"v2 payload tagged v3", {3, 2, 'h', '1', 0, 0, 0, 0x3C, 0, 1}});
  rows.push_back({"truncated", {v3.begin(), v3.end() - 1}});
  b = v3;
  b.push_back(0);
  rows.push_back({"trailing byte", b});
  for (const auto& row : rows) {
    r.store.put_raw("net", sealed_blob(row.second));
    GroupStore<NetCodec> g(r.store, &r.sink, kCtx);
    TEST_ASSERT_TRUE_MESSAGE(g.load() == LoadStatus::BadPayload, row.first);
    TEST_ASSERT_FALSE(g.get().public_state);
  }
}

static void test_net_clock_is_24_hour_by_default_and_round_trips() {
  TEST_ASSERT_FALSE(NetCodec::defaults(kCtx).clock_12h);
  Rig r;
  GroupStore<NetCodec> g(r.store, &r.sink, kCtx);
  g.load();
  TEST_ASSERT_FALSE(public_view(g.get()).clock_12h);
  NetPatch p;
  p.clock_12h = true;
  expect_ok(errs_of<NetCodec>(p), "clock_12h");
  TEST_ASSERT_TRUE(g.update(p).changed);
  TEST_ASSERT_FALSE_MESSAGE(g.update(p).changed, "same value, no write");
  GroupStore<NetCodec> again(r.store, &r.sink, kCtx);
  TEST_ASSERT_TRUE(again.load() == LoadStatus::Ok);
  TEST_ASSERT_TRUE(again.get() == g.get());
  TEST_ASSERT_TRUE(public_view(again.get()).clock_12h);
  TEST_ASSERT_FALSE(again.get().public_state);  // its neighbour in the blob
}

// What the version 3 firmware wrote: no clock format. It stays 24-hour.
static void test_net_version_3_blobs_load_with_a_24_hour_clock() {
  const std::vector<uint8_t> v3 = {3, 2, 'h', '1', 0, 0, 0, 0x3C, 0, 1, 1};
  Rig r;
  r.store.put_raw("net", sealed_blob(v3));
  GroupStore<NetCodec> g(r.store, &r.sink, kCtx);
  TEST_ASSERT_TRUE(g.load() == LoadStatus::Ok);
  TEST_ASSERT_EQUAL_UINT(0, r.store.write_attempts());
  TEST_ASSERT_TRUE(g.get().public_state);
  TEST_ASSERT_FALSE(g.get().clock_12h);
}

static void test_net_malformed_version_4_blobs_fall_back() {
  const std::vector<uint8_t> v4 = {4, 2, 'h', '1', 0, 0,
                                   0, 0x3C, 0, 1, 0, 1};
  Rig r;
  r.store.put_raw("net", sealed_blob(v4));
  GroupStore<NetCodec> ok(r.store, &r.sink, kCtx);
  TEST_ASSERT_TRUE(ok.load() == LoadStatus::Ok);
  TEST_ASSERT_TRUE(ok.get().clock_12h);
  std::vector<std::pair<const char*, std::vector<uint8_t>>> rows;
  std::vector<uint8_t> b = v4;
  b.back() = 2;
  rows.push_back({"switch is not 0 or 1", b});
  rows.push_back({"v3 payload tagged v4", {4, 2, 'h', '1', 0, 0, 0, 0x3C, 0, 1, 1}});
  b = v4;
  b.push_back(0);
  rows.push_back({"trailing byte", b});
  for (const auto& row : rows) {
    r.store.put_raw("net", sealed_blob(row.second));
    GroupStore<NetCodec> g(r.store, &r.sink, kCtx);
    TEST_ASSERT_TRUE_MESSAGE(g.load() == LoadStatus::BadPayload, row.first);
    TEST_ASSERT_FALSE(g.get().clock_12h);
  }
}

// The payload has no spare byte left: the longest values must still fit.
static void test_net_longest_values_fit_the_blob() {
  NetSettings v = NetCodec::defaults(kCtx);
  v.hostname.set(std::string(kHostnameMax, 'h'));
  v.ssid.set(std::string(kSsidMax, 's'));
  v.psk.set(std::string(kPskMax, 'p'));
  v.ntp_server.set(std::string(kHostMax, 'n'));
  v.clock_12h = true;
  uint8_t out[NetCodec::kMaxPayload];
  const size_t n = NetCodec::serialize(v, out, sizeof out);
  NetSettings back;
  TEST_ASSERT_TRUE(NetCodec::deserialize(NetCodec::kVersion, out, n, back));
  TEST_ASSERT_TRUE(back == v);
}

static void test_net_string_bounds() {
  struct Field {
    const char* name;
    size_t lo, hi;
    ErrorCode empty_code;  // what an empty value yields (if lo > 0)
    NetPatch (*mk)(std::string_view);
  };
  const Field fields[] = {
      {"hostname", 1, 32, ErrorCode::Required,
       [](std::string_view s) { NetPatch p; p.hostname = s; return p; }},
      {"ssid", 0, 32, ErrorCode::Required,
       [](std::string_view s) { NetPatch p; p.ssid = s; return p; }},
      {"psk", 8, 63, ErrorCode::Length,
       [](std::string_view s) { NetPatch p; p.psk = s; return p; }},
      {"ntp_server", 0, 64, ErrorCode::Required,
       [](std::string_view s) { NetPatch p; p.ntp_server = s; return p; }},
  };
  for (const Field& f : fields) {
    const std::string at_lo = rep(f.lo), at_hi = rep(f.hi),
                      over = rep(f.hi + 1);
    expect_ok(errs_of<NetCodec>(f.mk(at_lo)), f.name);
    expect_ok(errs_of<NetCodec>(f.mk(at_hi)), f.name);
    expect_one(errs_of<NetCodec>(f.mk(over)), f.name, ErrorCode::Length,
               f.name);
    if (f.lo > 0) {
      const std::string under = rep(f.lo - 1);
      // psk 7 chars is Length; hostname/empty is Required.
      expect_one(errs_of<NetCodec>(f.mk(under)), f.name, f.empty_code, f.name);
    }
  }
  // Psk is the one with a gap: empty (open network) is valid, 1..7 is not.
  NetPatch open_net;
  open_net.psk = "";
  expect_ok(errs_of<NetCodec>(open_net), "open network");
}

static void test_net_format_errors() {
  NetPatch p;
  p.hostname = "Bad_Name";
  expect_one(errs_of<NetCodec>(p), "hostname", ErrorCode::Format, "hostname");
  NetPatch q;
  q.ssid = std::string_view("ab\0c", 4);
  expect_one(errs_of<NetCodec>(q), "ssid", ErrorCode::Format, "ssid nul");
  NetPatch r;
  r.ntp_server = "ntp server";
  expect_one(errs_of<NetCodec>(r), "ntp_server", ErrorCode::Format, "ntp");
}

static void test_net_secret_is_write_only_with_keep_set_clear() {
  Rig r;
  GroupStore<NetCodec> g(r.store, &r.sink, kCtx);
  g.load();
  TEST_ASSERT_FALSE(public_view(g.get()).psk_set);

  NetPatch set;
  set.psk = "correct horse";
  TEST_ASSERT_TRUE(g.update(set).ok());
  TEST_ASSERT_TRUE(public_view(g.get()).psk_set);
  TEST_ASSERT_EQUAL_STRING("correct horse", g.get().psk.c_str());

  NetPatch keep;  // psk absent
  keep.ssid = "home";
  TEST_ASSERT_TRUE(g.update(keep).ok());
  TEST_ASSERT_EQUAL_STRING("correct horse", g.get().psk.c_str());
  TEST_ASSERT_TRUE(public_view(g.get()).psk_set);

  NetPatch clear;
  clear.clear_psk = true;
  TEST_ASSERT_TRUE(g.update(clear).ok());
  TEST_ASSERT_TRUE(g.get().psk.empty());
  TEST_ASSERT_FALSE(public_view(g.get()).psk_set);

  NetPatch set_again;
  set_again.psk = "another secret";
  TEST_ASSERT_TRUE(g.update(set_again).ok());
  NetPatch empty_value;  // present but empty also deletes
  empty_value.psk = "";
  TEST_ASSERT_TRUE(g.update(empty_value).ok());
  TEST_ASSERT_FALSE(public_view(g.get()).psk_set);
}

static void test_net_set_and_clear_together_is_a_conflict() {
  NetPatch p;
  p.psk = "some passphrase";
  p.clear_psk = true;
  expect_one(errs_of<NetCodec>(p), "psk", ErrorCode::Cross, "psk+clear");
  NetPatch ok;  // clearing while sending an empty value is consistent
  ok.psk = "";
  ok.clear_psk = true;
  expect_ok(errs_of<NetCodec>(ok), "empty+clear");
}

static void test_net_public_view_never_holds_the_secret() {
  NetSettings s = NetCodec::defaults(kCtx);
  s.psk.set("sup3r-s3cret-psk");
  const NetPublic v = public_view(s);
  TEST_ASSERT_TRUE(v.psk_set);
  TEST_ASSERT_FALSE(contains_bytes(&v, sizeof v, "sup3r-s3cret-psk"));
  TEST_ASSERT_FALSE(contains_bytes(&v, sizeof v, "s3cret"));
  TEST_ASSERT_EQUAL_STRING(s.hostname.c_str(), v.hostname.c_str());
}

static void test_net_atomic_rejection_with_several_errors() {
  Rig r;
  GroupStore<NetCodec> g(r.store, &r.sink, kCtx);
  g.load();
  NetPatch good;
  good.ssid = "keepme";
  TEST_ASSERT_TRUE(g.update(good).ok());
  const NetSettings before = g.get();
  const auto stored = r.store.raw("net");

  const std::string long_ssid = rep(33);
  NetPatch bad;
  bad.hostname = "UPPER";
  bad.ssid = long_ssid;
  bad.psk = "short";
  bad.ntp_server = "bad host";
  const Result res = g.update(bad);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Status::Invalid),
                        static_cast<int>(res.status));
  TEST_ASSERT_EQUAL_UINT(4, res.errors.size());
  TEST_ASSERT_TRUE(res.errors.has("hostname", ErrorCode::Format));
  TEST_ASSERT_TRUE(res.errors.has("ssid", ErrorCode::Length));
  TEST_ASSERT_TRUE(res.errors.has("psk", ErrorCode::Length));
  TEST_ASSERT_TRUE(res.errors.has("ntp_server", ErrorCode::Format));
  TEST_ASSERT_TRUE(g.get() == before);
  TEST_ASSERT_TRUE(r.store.raw("net") == stored);
  TEST_ASSERT_EQUAL_UINT(1, r.sink.count());
}

static void test_net_round_trip_with_all_fields() {
  Rig r;
  GroupStore<NetCodec> g(r.store, &r.sink, kCtx);
  g.load();
  const std::string psk = rep(63, 'p');
  NetPatch p;
  p.hostname = "kitchen-ac";
  p.ssid = "My Wi-Fi \xC3\xA9";
  p.psk = psk;
  p.ntp_server = "ntp.example.org";
  TEST_ASSERT_TRUE(g.update(p).ok());
  GroupStore<NetCodec> again(r.store, &r.sink, kCtx);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(LoadStatus::Ok),
                        static_cast<int>(again.load()));
  TEST_ASSERT_TRUE(again.get() == g.get());
  TEST_ASSERT_EQUAL_STRING("kitchen-ac", again.get().hostname.c_str());
}

// ---------------------------------------------------------------- mqtt -----

static void test_mqtt_defaults() {
  const MqttSettings d = MqttCodec::defaults(kCtx);
  TEST_ASSERT_TRUE(d.host.empty());
  TEST_ASSERT_EQUAL_UINT16(1883, d.port);
  TEST_ASSERT_TRUE(d.user.empty());
  TEST_ASSERT_TRUE(d.password.empty());
  TEST_ASSERT_EQUAL_STRING("demo/{host}", d.base_topic.c_str());
  TEST_ASSERT_TRUE(d.discovery);
  TEST_ASSERT_EQUAL_STRING("homeassistant", d.discovery_prefix.c_str());
}

static void test_mqtt_numeric_bounds() {
  int_bounds<MqttCodec>("port", 1, 65535, [](int32_t v) {
    MqttPatch p;
    p.port = v;
    return p;
  });
}

static void test_mqtt_string_bounds() {
  struct Field {
    const char* name;
    size_t lo, hi;
    ErrorCode under;
    MqttPatch (*mk)(std::string_view);
  };
  const Field fields[] = {
      {"host", 0, 64, ErrorCode::Required,
       [](std::string_view s) { MqttPatch p; p.host = s; return p; }},
      {"user", 0, 64, ErrorCode::Required,
       [](std::string_view s) { MqttPatch p; p.user = s; return p; }},
      {"password", 0, 64, ErrorCode::Required,
       [](std::string_view s) { MqttPatch p; p.password = s; return p; }},
      {"base_topic", 1, 64, ErrorCode::Required,
       [](std::string_view s) { MqttPatch p; p.base_topic = s; return p; }},
      {"discovery_prefix", 1, 32, ErrorCode::Required,
       [](std::string_view s) {
         MqttPatch p;
         p.discovery_prefix = s;
         return p;
       }},
  };
  for (const Field& f : fields) {
    const std::string at_lo = rep(f.lo), at_hi = rep(f.hi),
                      over = rep(f.hi + 1);
    expect_ok(errs_of<MqttCodec>(f.mk(at_lo)), f.name);
    expect_ok(errs_of<MqttCodec>(f.mk(at_hi)), f.name);
    expect_one(errs_of<MqttCodec>(f.mk(over)), f.name, ErrorCode::Length,
               f.name);
    if (f.lo > 0) {
      expect_one(errs_of<MqttCodec>(f.mk(std::string_view())), f.name,
                 f.under, f.name);
    }
  }
}

static void test_mqtt_format_errors() {
  struct Case {
    const char* field;
    MqttPatch p;
  };
  MqttPatch host, user, pass, topic, prefix;
  host.host = "bro ker";
  user.user = "a\nb";
  pass.password = std::string_view("p\0w", 3);
  topic.base_topic = "e4m/#";
  prefix.discovery_prefix = "ha/+";
  expect_one(errs_of<MqttCodec>(host), "host", ErrorCode::Format, "host");
  expect_one(errs_of<MqttCodec>(user), "user", ErrorCode::Format, "user");
  expect_one(errs_of<MqttCodec>(pass), "password", ErrorCode::Format, "pass");
  expect_one(errs_of<MqttCodec>(topic), "base_topic", ErrorCode::Format,
             "topic");
  expect_one(errs_of<MqttCodec>(prefix), "discovery_prefix", ErrorCode::Format,
             "prefix");
}

static void test_mqtt_password_secret_semantics() {
  Rig r;
  GroupStore<MqttCodec> g(r.store, &r.sink, kCtx);
  g.load();
  TEST_ASSERT_FALSE(public_view(g.get()).password_set);

  MqttPatch set;
  set.password = "broker-pass";
  set.host = "broker.local";
  TEST_ASSERT_TRUE(g.update(set).ok());
  TEST_ASSERT_TRUE(public_view(g.get()).password_set);

  MqttPatch keep;
  keep.port = 8883;
  TEST_ASSERT_TRUE(g.update(keep).ok());
  TEST_ASSERT_EQUAL_STRING("broker-pass", g.get().password.c_str());

  const MqttPublic v = public_view(g.get());
  TEST_ASSERT_FALSE(contains_bytes(&v, sizeof v, "broker-pass"));
  TEST_ASSERT_EQUAL_STRING("broker.local", v.host.c_str());

  MqttPatch conflict;
  conflict.password = "x";
  conflict.clear_password = true;
  expect_one(errs_of<MqttCodec>(g.get(), conflict), "password",
             ErrorCode::Cross, "conflict");

  MqttPatch clear;
  clear.clear_password = true;
  TEST_ASSERT_TRUE(g.update(clear).ok());
  TEST_ASSERT_TRUE(g.get().password.empty());
  TEST_ASSERT_FALSE(public_view(g.get()).password_set);
  TEST_ASSERT_EQUAL_STRING("broker.local", g.get().host.c_str());
}

static void test_mqtt_atomic_rejection_with_several_errors() {
  Rig r;
  GroupStore<MqttCodec> g(r.store, &r.sink, kCtx);
  g.load();
  const MqttSettings before = g.get();

  const std::string long_user = rep(65);
  MqttPatch bad;
  bad.host = "bad host";
  bad.port = 0;
  bad.user = long_user;
  bad.base_topic = "a//b";
  bad.discovery_prefix = "";
  bad.discovery = false;  // valid, must not leak through
  const Result res = g.update(bad);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(Status::Invalid),
                        static_cast<int>(res.status));
  TEST_ASSERT_EQUAL_UINT(5, res.errors.size());
  TEST_ASSERT_TRUE(res.errors.has("host", ErrorCode::Format));
  TEST_ASSERT_TRUE(res.errors.has("port", ErrorCode::Range));
  TEST_ASSERT_TRUE(res.errors.has("user", ErrorCode::Length));
  TEST_ASSERT_TRUE(res.errors.has("base_topic", ErrorCode::Format));
  TEST_ASSERT_TRUE(res.errors.has("discovery_prefix", ErrorCode::Required));
  TEST_ASSERT_TRUE(g.get() == before);
  TEST_ASSERT_TRUE(g.get().discovery);
  TEST_ASSERT_EQUAL_UINT(0, r.store.write_attempts());
  TEST_ASSERT_EQUAL_UINT(0, r.sink.count());
}

static void test_mqtt_round_trip_with_all_fields() {
  Rig r;
  GroupStore<MqttCodec> g(r.store, &r.sink, kCtx);
  g.load();
  const std::string pw = rep(64, 'x');
  MqttPatch p;
  p.host = "192.168.1.10";
  p.port = 8883;
  p.user = "user";
  p.password = pw;
  p.base_topic = "home/{host}/ac";
  p.discovery = false;
  p.discovery_prefix = "ha";
  TEST_ASSERT_TRUE(g.update(p).ok());
  GroupStore<MqttCodec> again(r.store, &r.sink, kCtx);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(LoadStatus::Ok),
                        static_cast<int>(again.load()));
  TEST_ASSERT_TRUE(again.get() == g.get());
  TEST_ASSERT_FALSE(again.get().discovery);
  TEST_ASSERT_EQUAL_UINT16(8883, again.get().port);
}

static void test_mqtt_tls_is_off_until_asked_for_and_survives_a_reload() {
  Rig r;
  GroupStore<MqttCodec> g(r.store, &r.sink, kCtx);
  g.load();
  TEST_ASSERT_FALSE(g.get().tls);
  MqttPatch p;
  p.tls = true;
  TEST_ASSERT_TRUE(g.update(p).changed);
  TEST_ASSERT_TRUE(public_view(g.get()).tls);
  GroupStore<MqttCodec> again(r.store, &r.sink, kCtx);
  again.load();
  TEST_ASSERT_TRUE(again.get().tls);
}

// Version 1 as e4z-mvhr wrote it, and as e4m-hvac did with env_interval_s
// behind it. Both keep every value; TLS starts off.
static std::vector<uint8_t> mqtt_v1() {
  return {1, 2, 'm', 'q', 0x5B, 0x07,  // host, port 1883
          1, 'u', 1, 'p', 1, 'b',      // user, password, base topic
          0, 2, 'h', 'a'};             // discovery off, prefix
}

static void test_mqtt_v1_records_of_both_projects_load() {
  std::vector<uint8_t> e4m = mqtt_v1();
  e4m.push_back(120);
  e4m.push_back(0);
  for (const auto& body : {mqtt_v1(), e4m}) {
    Rig r;
    r.store.put_raw("mqtt", sealed_blob(body));
    GroupStore<MqttCodec> g(r.store, &r.sink, kCtx);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(LoadStatus::Ok),
                          static_cast<int>(g.load()));
    TEST_ASSERT_EQUAL_STRING("mq", g.get().host.c_str());
    TEST_ASSERT_EQUAL_STRING("p", g.get().password.c_str());
    TEST_ASSERT_EQUAL_STRING("ha", g.get().discovery_prefix.c_str());
    TEST_ASSERT_FALSE(g.get().discovery);
    TEST_ASSERT_FALSE(g.get().tls);
    TEST_ASSERT_EQUAL_UINT16(body.size() == 18 ? 120 : 0, g.get().v1_tail);
    TEST_ASSERT_EQUAL_UINT(0, r.store.write_attempts());
  }
}

static void test_mqtt_records_of_a_wrong_length_are_refused() {
  std::vector<uint8_t> one_over = mqtt_v1();
  one_over.push_back(1);
  std::vector<uint8_t> three_over = mqtt_v1();
  three_over.insert(three_over.end(), {1, 2, 3});
  std::vector<uint8_t> v2_without_tls = mqtt_v1();
  v2_without_tls[0] = 2;
  std::vector<uint8_t> v2_bad_tls = v2_without_tls;
  v2_bad_tls.push_back(2);
  for (const auto& body :
       {one_over, three_over, v2_without_tls, v2_bad_tls}) {
    Rig r;
    r.store.put_raw("mqtt", sealed_blob(body));
    GroupStore<MqttCodec> g(r.store, &r.sink, kCtx);
    TEST_ASSERT_NOT_EQUAL(static_cast<int>(LoadStatus::Ok),
                          static_cast<int>(g.load()));
    TEST_ASSERT_TRUE(g.get().host.empty());
  }
}

// ---------------------------------------------------------------- auth -----

static void test_auth_is_an_opaque_versioned_record() {
  Rig r;
  GroupStore<AuthCodec> g(r.store, &r.sink, kCtx);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(LoadStatus::Missing),
                        static_cast<int>(g.load()));
  TEST_ASSERT_FALSE(public_view(g.get()).set);

  uint8_t rec[kAuthMax];
  for (size_t i = 0; i < sizeof rec; ++i) rec[i] = static_cast<uint8_t>(i * 3);
  AuthPatch p{rec, 52};
  TEST_ASSERT_TRUE(g.update(p).ok());
  TEST_ASSERT_TRUE(public_view(g.get()).set);
  TEST_ASSERT_EQUAL_UINT(1, r.sink.count());
  TEST_ASSERT_EQUAL_INT(static_cast<int>(e4m::ConfigGroup::Auth),
                        static_cast<int>(r.sink.calls[0]));

  GroupStore<AuthCodec> again(r.store, &r.sink, kCtx);
  TEST_ASSERT_EQUAL_INT(static_cast<int>(LoadStatus::Ok),
                        static_cast<int>(again.load()));
  TEST_ASSERT_EQUAL_UINT(52, again.get().len);
  TEST_ASSERT_EQUAL_MEMORY(rec, again.get().data.data(), 52);
}

static void test_auth_record_size_bounds() {
  uint8_t rec[kAuthMax + 1] = {};
  expect_one(errs_of<AuthCodec>(AuthPatch{rec, 0}), "auth", ErrorCode::Required,
             "len 0");
  expect_one(errs_of<AuthCodec>(AuthPatch{nullptr, 8}), "auth",
             ErrorCode::Required, "null");
  expect_ok(errs_of<AuthCodec>(AuthPatch{rec, 1}), "len 1");
  expect_ok(errs_of<AuthCodec>(AuthPatch{rec, kAuthMax}), "len max");
  expect_one(errs_of<AuthCodec>(AuthPatch{rec, kAuthMax + 1}), "auth",
             ErrorCode::Length, "len max+1");
}

static void test_auth_public_view_has_no_bytes() {
  AuthRecord rec;
  rec.len = 4;
  std::memcpy(rec.data.data(), "KEY!", 4);
  const AuthPublic v = public_view(rec);
  TEST_ASSERT_TRUE(v.set);
  TEST_ASSERT_FALSE(contains_bytes(&v, sizeof v, "KEY!"));
}

void run_groups_tests() {
  RUN_TEST(test_net_defaults_use_the_mac);
  RUN_TEST(test_net_time_zone_defaults_and_bounds);
  RUN_TEST(test_net_time_zone_round_trip_and_public_view);
  RUN_TEST(test_net_version_1_blobs_load_with_utc);
  RUN_TEST(test_net_malformed_version_2_blobs_fall_back);
  RUN_TEST(test_net_public_state_is_off_by_default_and_round_trips);
  RUN_TEST(test_net_version_2_blobs_load_with_the_switch_off);
  RUN_TEST(test_net_malformed_version_3_blobs_fall_back);
  RUN_TEST(test_net_clock_is_24_hour_by_default_and_round_trips);
  RUN_TEST(test_net_version_3_blobs_load_with_a_24_hour_clock);
  RUN_TEST(test_net_malformed_version_4_blobs_fall_back);
  RUN_TEST(test_net_longest_values_fit_the_blob);
  RUN_TEST(test_net_string_bounds);
  RUN_TEST(test_net_format_errors);
  RUN_TEST(test_net_secret_is_write_only_with_keep_set_clear);
  RUN_TEST(test_net_set_and_clear_together_is_a_conflict);
  RUN_TEST(test_net_public_view_never_holds_the_secret);
  RUN_TEST(test_net_atomic_rejection_with_several_errors);
  RUN_TEST(test_net_round_trip_with_all_fields);
  RUN_TEST(test_mqtt_defaults);
  RUN_TEST(test_mqtt_numeric_bounds);
  RUN_TEST(test_mqtt_string_bounds);
  RUN_TEST(test_mqtt_format_errors);
  RUN_TEST(test_mqtt_password_secret_semantics);
  RUN_TEST(test_mqtt_atomic_rejection_with_several_errors);
  RUN_TEST(test_mqtt_round_trip_with_all_fields);
  RUN_TEST(test_mqtt_tls_is_off_until_asked_for_and_survives_a_reload);
  RUN_TEST(test_mqtt_v1_records_of_both_projects_load);
  RUN_TEST(test_mqtt_records_of_a_wrong_length_are_refused);
  RUN_TEST(test_auth_is_an_opaque_versioned_record);
  RUN_TEST(test_auth_record_size_bounds);
  RUN_TEST(test_auth_public_view_has_no_bytes);
}
