#include "e4m/mqtt_link/bridge_core.hpp"

#include <algorithm>

#include "e4m/mqtt_link/rx_assembler.hpp"
#include "e4m/product.hpp"

namespace e4m::mqtt_link {
namespace {

constexpr uint64_t kMicro = 1000000ull;
constexpr size_t kMaxLogLine = 256;

bool hex6(std::string_view s) {
  if (s.size() != 6) return false;
  for (char c : s) {
    const bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') ||
                    (c >= 'A' && c <= 'F');
    if (!ok) return false;
  }
  return true;
}

bool prefix_ok(const EngineConfig& cfg) {
  return check_topic_path(cfg.discovery_prefix, kMaxDiscoveryPrefix) ==
         TopicError::None;
}

}  // namespace

// ---- configuration ---------------------------------------------------------

ConfigStatus BridgeCore::check(const EngineConfig& cfg, TopicError topics) {
  if (topics == TopicError::BadHostname) return ConfigStatus::BadHostname;
  if (topics != TopicError::None) return ConfigStatus::BadBaseTopic;
  if (!hex6(cfg.node_id)) return ConfigStatus::BadNodeId;
  return prefix_ok(cfg) ? ConfigStatus::Ok : ConfigStatus::BadDiscoveryPrefix;
}

void BridgeCore::commit(const EngineConfig& cfg, const CoreTopics& topics,
                        bool moved, bool entities) {
  const bool was_valid = valid_;
  const bool usable = prefix_ok(cfg);
  const std::string_view prefix =
      usable ? cfg.discovery_prefix : std::string_view();
  const std::string_view fw = cfg.fw_version.substr(0, 32);
  const bool discovery = cfg.discovery && usable;

  const bool base_changed =
      was_valid && (topics_.base.view() != topics.base.view() ||
                    hostname_.view() != cfg.hostname || moved);
  const bool prefix_changed = prefix_.view() != prefix;
  const bool announce =
      !was_valid || entities || discovery_ != discovery || prefix_changed ||
      hostname_.view() != cfg.hostname || node_.view() != cfg.node_id ||
      fw_.view() != fw;

  topics_ = topics;
  hostname_.assign(cfg.hostname);
  node_.assign(cfg.node_id);
  device_id_.assign(product::kDeviceIdPrefix);
  device_id_.append(cfg.node_id);
  fw_.assign(fw);
  prefix_.assign(prefix);
  discovery_ = discovery;
  valid_ = true;

  if (base_changed && connected_) reconnect_required_ = true;
  if (was_valid && prefix_changed) disc_.forget();
  if (announce && !reconnect_required_) restart_discovery();
}

Lwt BridgeCore::lwt() const {
  return Lwt{topics_.availability.view(), kOffline};
}

void BridgeCore::restart_discovery() {
  if (connected_ && (phase_ == Phase::Discovery || phase_ == Phase::Running)) {
    disc_.start();
  }
}

// ---- lifecycle -------------------------------------------------------------

void BridgeCore::reset_transient() {
  result_head_ = 0;
  result_count_ = 0;
  pending_id_count_ = 0;
  disc_.cancel();
  sys_dirty_ = false;
  sys_pub_.reset();
  fail_until_ = 0;
  sub_index_ = 0;
  reset_product();
}

void BridgeCore::on_rebooting() { rebooting_ = true; }

void BridgeCore::on_reboot_cancelled() {
  if (!rebooting_) return;
  rebooting_ = false;
  offline_sent_ = false;
  if (connected_) {
    reset_transient();
    phase_ = Phase::Online;
  }
}

void BridgeCore::on_link(bool connected) {
  reset_transient();
  if (connected && valid_) {
    connected_ = true;
    phase_ = Phase::Online;
  } else {
    connected_ = false;
    phase_ = Phase::Idle;
    reconnect_required_ = false;
  }
}

void BridgeCore::note_failure(uint64_t now) {
  ++core_stats_.publish_failures;
  fail_until_ = now + kRetryGapUs;
}

bool BridgeCore::send(const Topic& topic, std::string_view payload,
                      uint8_t qos, bool retain, uint64_t now) {
  if (!tx_.publish(topic.view(), payload, qos, retain)) {
    note_failure(now);
    return false;
  }
  fail_until_ = 0;
  return true;
}

DiscoverySequencer::Step BridgeCore::run_discovery(uint64_t now) {
  DiscoveryContext ctx;
  ctx.prefix = prefix_.view();
  ctx.node = node_.view();
  ctx.base = topics_.base.view();
  ctx.device = {device_id_.view(), hostname_.view(), product::kManufacturer,
                product::kModel, fw_.view()};
  const uint32_t before = disc_.build_failures();
  const auto step =
      disc_.step(tx_, catalog(), ctx, scratch_.data(), scratch_.size());
  core_stats_.build_failures += disc_.build_failures() - before;
  if (step == DiscoverySequencer::Step::Failed) {
    note_failure(now);
  } else if (step != DiscoverySequencer::Step::Idle) {
    fail_until_ = 0;
  }
  return step;
}

// Commands of the product, sys/set, then what it follows of other devices.
bool BridgeCore::run_subscriptions(uint64_t now) {
  Sub subs[2 * kMaxProductSubs + 1];
  size_t n = commands(subs);
  subs[n++] = Sub{topics_.sys_set.view(), 1};
  n += foreign(subs + n);
  while (sub_index_ < n) {
    if (!tx_.subscribe(subs[sub_index_].topic, subs[sub_index_].qos)) {
      note_failure(now);
      return false;
    }
    ++sub_index_;
  }
  return true;
}

void BridgeCore::tick(uint64_t now) {
  if (!valid_ || !connected_) return;
  if (rebooting_) {
    if (!offline_sent_ &&
        send(topics_.availability, kOffline, 1, true, now)) {
      offline_sent_ = true;
    }
    return;
  }
  if (reconnect_required_) return;

  if (phase_ == Phase::Online) {
    if (!send(topics_.availability, kOnline, 1, true, now)) return;
    phase_ = Phase::Subscribe;
    sub_index_ = 0;
  }
  if (phase_ == Phase::Subscribe) {
    if (!run_subscriptions(now)) return;
    disc_.start();
    phase_ = Phase::Discovery;
  }
  if (phase_ == Phase::Discovery) {
    const auto step = run_discovery(now);
    if (step == DiscoverySequencer::Step::Sent ||
        step == DiscoverySequencer::Step::Failed) {
      return;
    }
    phase_ = Phase::Running;
    sys_dirty_ = true;
    begin_product();
  }

  if (disc_.active() &&
      run_discovery(now) == DiscoverySequencer::Step::Failed) {
    return;
  }
  if (!send_results(now) || !send_product(now)) return;
  if (sys_dirty_ || sys_pub_.ready(now)) send_sys_state(now);
}

uint64_t BridgeCore::next_due_us() const {
  if (!valid_ || !connected_) return UINT64_MAX;
  if (rebooting_) return offline_sent_ ? UINT64_MAX : fail_until_;
  if (reconnect_required_) return UINT64_MAX;
  if (phase_ != Phase::Running) return fail_until_;
  const bool now = disc_.active() || result_count_ > 0 || sys_dirty_;
  const uint64_t due =
      now ? 0 : std::min(sys_pub_.ready_at(), product_due_us());
  return std::max(due, fail_until_);
}

// ---- inbound ---------------------------------------------------------------

void BridgeCore::on_message(std::string_view topic, std::string_view payload,
                            bool retained) {
  if (!valid_ || !connected_ || rebooting_) return;
  Sub subs[kMaxProductSubs];
  for (size_t i = 0, n = foreign(subs); i < n; ++i) {
    if (topic != subs[i].topic) continue;
    on_foreign(i, payload, retained);
    return;
  }
  if (retained) {
    ++core_stats_.retained_ignored;
    return;
  }
  const bool is_sys = topic == topics_.sys_set.view();
  const size_t n = commands(subs);
  size_t hit = 0;
  while (hit < n && topic != subs[hit].topic) ++hit;
  if (!is_sys && hit == n) {
    ++core_stats_.unknown_topic;
    return;
  }
  if (payload.size() > kMaxCommandBytes) {
    ++core_stats_.oversize_dropped;
    return;
  }
  if (is_sys) {
    handle_sys_set(payload);
  } else {
    on_command(hit, payload);
  }
}

uint32_t BridgeCore::take_oversize_notice(uint64_t now_us) {
  const uint32_t fresh = core_stats_.oversize_dropped - oversize_noticed_;
  if (fresh == 0 || !oversize_notice_.ready(now_us)) return 0;
  oversize_noticed_ = core_stats_.oversize_dropped;
  oversize_notice_.mark(now_us);
  return fresh;
}

void BridgeCore::handle_sys_set(std::string_view payload) {
  const SysSetParse p = parse_sys_set(payload);
  if (p.error != CmdParseError::None) {
    ++core_stats_.sys_set_rejected;
    log_line("sys/set rejected");
    return;
  }
  ++core_stats_.sys_set_accepted;
  if (p.mqtt_log || p.trace) {
    if (p.mqtt_log) dbg_log_ = *p.mqtt_log;
    if (p.trace) dbg_trace_ = *p.trace;
    core_sink_.set_debug(p.mqtt_log, p.trace);
  }
  if (p.reboot) core_sink_.request_reboot();
}

// ---- commands and results --------------------------------------------------

uint32_t BridgeCore::next_cmd_id() {
  return kMqttCmdIdBase + (cmd_counter_++ & 0x7FFFFFFFu);
}

uint32_t BridgeCore::accept_command() {
  if (pending_id_count_ == kPendingIdCap) {
    std::copy(pending_ids_.begin() + 1, pending_ids_.end(),
              pending_ids_.begin());
    --pending_id_count_;
  }
  const uint32_t id = next_cmd_id();
  pending_ids_[pending_id_count_++] = id;
  return id;
}

void BridgeCore::reject_command(std::string_view token) {
  queue_result({next_cmd_id(), false, token});
}

bool BridgeCore::finish_command(uint32_t id, bool ok, std::string_view token) {
  if (!forget_id(id) || !connected_) return false;
  queue_result({id, ok, ok ? std::string_view() : token});
  return true;
}

bool BridgeCore::forget_id(uint32_t id) {
  for (size_t i = 0; i < pending_id_count_; ++i) {
    if (pending_ids_[i] != id) continue;
    std::copy(pending_ids_.begin() + i + 1,
              pending_ids_.begin() + pending_id_count_,
              pending_ids_.begin() + i);
    --pending_id_count_;
    return true;
  }
  return false;
}

void BridgeCore::queue_result(const PendingResult& r) {
  if (result_count_ == kResultCap) {
    result_head_ = (result_head_ + 1) % kResultCap;
    --result_count_;
    ++core_stats_.results_dropped;
  }
  results_[(result_head_ + result_count_) % kResultCap] = r;
  ++result_count_;
}

bool BridgeCore::send_results(uint64_t now) {
  while (result_count_ > 0) {
    const PendingResult& r = results_[result_head_];
    json::Writer w(scratch_.data(), kMaxStatePayload + 1);
    if (write_result(w, {r.id, r.ok, r.error})) {
      if (!tx_.publish(result_topic(), w.view(), 1, false)) {
        note_failure(now);
        return false;
      }
      fail_until_ = 0;
    } else {
      ++core_stats_.build_failures;
    }
    result_head_ = (result_head_ + 1) % kResultCap;
    --result_count_;
  }
  return true;
}

// ---- system ----------------------------------------------------------------

void BridgeCore::on_net_up(uint32_t ip4, int8_t rssi) {
  if (!ip4_ || *ip4_ != ip4) sys_dirty_ = true;
  ip4_ = ip4;
  rssi_ = rssi;
}

void BridgeCore::on_net_down() {
  ip4_.reset();
  rssi_.reset();
}

void BridgeCore::on_rssi(int8_t rssi) { rssi_ = rssi; }

bool BridgeCore::send_sys_state(uint64_t now) {
  const SysInfo si = sys_.read();
  SysStateView v;
  v.fw = fw_.view();
  v.ip4 = ip4_;
  v.rssi = rssi_;
  v.uptime_s = now / kMicro;
  v.heap_free = si.heap_free;
  v.reset = si.reset.substr(0, 24);
  if (!send_doc(topics_.sys_state, now,
                [&](json::Writer& w) { return write_sys_state(w, v); })) {
    return false;
  }
  sys_dirty_ = false;
  sys_pub_.mark(now);
  return true;
}

void BridgeCore::set_debug_flags(bool mqtt_log, bool trace) {
  dbg_log_ = mqtt_log;
  dbg_trace_ = trace;
}

void BridgeCore::log_line(std::string_view line) {
  if (!dbg_log_ || !running()) return;
  tx_.publish(topics_.debug_log.view(), line.substr(0, kMaxLogLine), 0, false);
}

}  // namespace e4m::mqtt_link
