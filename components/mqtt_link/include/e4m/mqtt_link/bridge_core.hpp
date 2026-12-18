#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

#include "e4m/mqtt_link/config.hpp"
#include "e4m/mqtt_link/core_topics.hpp"
#include "e4m/mqtt_link/discovery.hpp"
#include "e4m/mqtt_link/payloads.hpp"
#include "e4m/mqtt_link/throttle.hpp"
#include "e4m/mqtt_link/transport.hpp"

namespace e4m::mqtt_link {

// Command ids of MQTT origin live above this value so they can never
// collide with ids issued by REST (which counts up from 1).
constexpr uint32_t kMqttCmdIdBase = 0x80000000u;

constexpr uint64_t kRetryGapUs = 500ull * 1000;  // after a failed publish
constexpr uint64_t kOversizeNoticeGapUs = 10ull * 1000000ull;

enum class ConfigStatus : uint8_t {
  Ok,
  BadBaseTopic,        // fatal: the bridge stays inert
  BadHostname,         // fatal
  BadNodeId,           // fatal
  BadDiscoveryPrefix,  // not fatal: discovery is forced off
  BadForeignTopic,     // not fatal: a topic of another device is not followed
  BadForeignPath,      // not fatal: same, for the path inside its document
};

struct CoreStats {
  uint32_t retained_ignored = 0;  // retained messages seen (never acted on)
  uint32_t oversize_dropped = 0;  // payload > kMaxCommandBytes
  uint32_t unknown_topic = 0;
  uint32_t sys_set_accepted = 0;
  uint32_t sys_set_rejected = 0;
  uint32_t publish_failures = 0;
  uint32_t results_dropped = 0;
  uint32_t build_failures = 0;  // a document did not fit its buffer
};

// Where the commands of sys/set go.
class ICoreSink {
 public:
  virtual ~ICoreSink() = default;
  virtual void request_reboot() = 0;
  // nullopt = leave that switch unchanged. Runtime only, never persisted.
  virtual void set_debug(std::optional<bool> mqtt_log,
                         std::optional<bool> trace) = 0;
};

struct SysInfo {
  uint32_t heap_free = 0;
  std::string_view reset;  // reset reason token, e.g. "power_on"
};

// Read when sys/state is built; uptime comes from the tick clock.
class ISysInfo {
 public:
  virtual ~ISysInfo() = default;
  virtual SysInfo read() const = 0;
};

// Pure MQTT core: availability, subscriptions, discovery, command results,
// sys/* and debug/*. Handlers only record; tick() publishes, so the glue
// calls tick(now) after every handler and again at next_due_us().
class BridgeCore {
 public:
  BridgeCore(ITransport& tx, ICoreSink& sink, ISysInfo& sys, CoreStats& stats)
      : tx_(tx), core_sink_(sink), sys_(sys), core_stats_(stats) {}
  virtual ~BridgeCore() = default;
  BridgeCore(const BridgeCore&) = delete;
  BridgeCore& operator=(const BridgeCore&) = delete;

  bool valid() const { return valid_; }
  // True after a config change that moves the base topic (LWT, subscriptions
  // follow it): the glue must reconnect. Cleared by on_link(false).
  bool reconnect_required() const { return reconnect_required_; }
  Lwt lwt() const;
  // Oversize command payloads dropped since the last non-zero return, at
  // most once per kOversizeNoticeGapUs (0 = nothing to say yet).
  uint32_t take_oversize_notice(uint64_t now_us);

  // A planned restart is scheduled: publish the retained `offline` (QoS 1)
  // at once and nothing else from now on, not even after a reconnect. The
  // glue gives the transport time to flush before the restart fires.
  void on_rebooting();
  // The announced restart will not happen (a failed factory reset): announce
  // `online` again and run the connect sequence as after a reconnect.
  void on_reboot_cancelled();
  bool rebooting() const { return rebooting_; }

  // Transport lifecycle.
  void on_link(bool connected);
  void tick(uint64_t now_us);
  // Absolute time of the next useful tick; 0 = now, UINT64_MAX = idle.
  uint64_t next_due_us() const;

  // Incoming message. Only a topic the product follows may be retained.
  void on_message(std::string_view topic, std::string_view payload,
                  bool retained);

  void on_net_up(uint32_t ip4, int8_t rssi);
  void on_net_down();
  void on_rssi(int8_t rssi);

  // Drops silently unless debug.mqtt_log is on.
  void on_debug_log(std::string_view line) { log_line(line); }
  // Mirror switches changed elsewhere (REST); sys/set updates them itself.
  void set_debug_flags(bool mqtt_log, bool trace);
  bool debug_mqtt_log() const { return dbg_log_; }
  bool debug_trace() const { return dbg_trace_; }
  // The wall clock is known: `epoch_s` was the time at uptime `at_us`.
  virtual void on_time_synced(int64_t, uint64_t) {}

 protected:
  struct Sub {
    std::string_view topic;
    uint8_t qos = 1;
  };
  static constexpr size_t kMaxProductSubs = 4;  // of each kind

  // ---- what a product fills in ----
  virtual const IEntityCatalog& catalog() const = 0;
  // Command topics, handed to on_command() by their index. Never retained.
  virtual size_t commands(Sub* out) const = 0;
  virtual void on_command(size_t index, std::string_view payload) = 0;
  // Where results of commands go.
  virtual std::string_view result_topic() const = 0;
  // Topics of other devices; any size, retained or not.
  virtual size_t foreign(Sub*) const { return 0; }
  virtual void on_foreign(size_t, std::string_view, bool) {}
  // Publishes what is due; false when the transport refused.
  virtual bool send_product(uint64_t now) = 0;
  virtual uint64_t product_due_us() const = 0;
  virtual void reset_product() = 0;  // the link changed
  virtual void begin_product() = 0;  // connected, discovery sent

  // ---- what a product uses ----
  // First half of configure(): the fatal checks. Second half: takes over a
  // valid configuration. `moved`: subscriptions changed, `entities`: the
  // catalog changed.
  static ConfigStatus check(const EngineConfig& cfg, TopicError topics);
  static bool fatal(ConfigStatus s) {
    return s != ConfigStatus::Ok && s < ConfigStatus::BadDiscoveryPrefix;
  }
  void commit(const EngineConfig& cfg, const CoreTopics& topics, bool moved,
              bool entities);
  bool discovery_on() const { return discovery_; }
  bool connected() const { return connected_; }
  bool running() const { return connected_ && phase_ == Phase::Running; }
  void restart_discovery();

  // False = transport refused (retry later).
  bool send(const Topic& topic, std::string_view payload, uint8_t qos,
            bool retain, uint64_t now);
  // Builds with `write(Writer&) -> bool` and publishes a retained QoS 0
  // state. A document that does not fit counts as sent: never spin on it.
  template <class WriteFn>
  bool send_doc(const Topic& topic, uint64_t now, WriteFn write) {
    json::Writer w(scratch_.data(), kMaxStatePayload + 1);
    if (write(w)) return send(topic, w.view(), 0, true, now);
    ++core_stats_.build_failures;
    return true;
  }
  // One line of the product's trace stream, dropped unless it is on.
  template <class WriteFn>
  void trace(WriteFn write) {
    if (!dbg_trace_ || !running()) return;
    json::Writer w(scratch_.data(), kMaxStatePayload + 1);
    if (write(w)) tx_.publish(topics_.debug_trace.view(), w.view(), 0, false);
  }
  void log_line(std::string_view line);

  // A command accepted under this id gets exactly one result, through
  // finish(); a refused one through reject(). Tokens are static text.
  uint32_t accept_command();
  void reject_command(std::string_view token);
  // False for an id that is not ours or already answered.
  bool finish_command(uint32_t id, bool ok, std::string_view token);

 private:
  enum class Phase : uint8_t { Idle, Online, Subscribe, Discovery, Running };
  struct PendingResult {
    uint32_t id = 0;
    bool ok = false;
    std::string_view error;
  };
  static constexpr size_t kResultCap = 8;
  static constexpr size_t kPendingIdCap = 16;

  bool send_sys_state(uint64_t now);
  bool send_results(uint64_t now);
  DiscoverySequencer::Step run_discovery(uint64_t now);
  bool run_subscriptions(uint64_t now);
  void handle_sys_set(std::string_view payload);
  uint32_t next_cmd_id();
  bool forget_id(uint32_t id);
  void queue_result(const PendingResult& r);
  void reset_transient();
  void note_failure(uint64_t now);

  ITransport& tx_;
  ICoreSink& core_sink_;
  ISysInfo& sys_;
  CoreStats& core_stats_;

  // Configuration (copied).
  bool valid_ = false;
  bool reconnect_required_ = false;
  bool rebooting_ = false;
  bool offline_sent_ = false;
  bool discovery_ = false;
  CoreTopics topics_;
  FixedText<kMaxHostname> hostname_;
  FixedText<6> node_;
  FixedText<16> device_id_;
  FixedText<32> fw_;
  FixedText<kMaxDiscoveryPrefix> prefix_;

  // Link.
  bool connected_ = false;
  Phase phase_ = Phase::Idle;
  size_t sub_index_ = 0;
  DiscoverySequencer disc_;
  uint64_t fail_until_ = 0;

  // Commands and results.
  uint32_t cmd_counter_ = 0;
  std::array<uint32_t, kPendingIdCap> pending_ids_{};
  size_t pending_id_count_ = 0;
  std::array<PendingResult, kResultCap> results_{};
  size_t result_head_ = 0;
  size_t result_count_ = 0;

  // System.
  std::optional<uint32_t> ip4_;
  std::optional<int> rssi_;
  bool sys_dirty_ = false;
  Throttle sys_pub_{60ull * 1000000ull};

  bool dbg_log_ = false;
  bool dbg_trace_ = false;

  uint32_t oversize_noticed_ = 0;
  Throttle oversize_notice_{kOversizeNoticeGapUs};

  std::array<char, kMaxDiscoveryPayload + 1> scratch_{};
};

}  // namespace e4m::mqtt_link
