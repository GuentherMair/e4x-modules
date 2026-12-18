#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <optional>
#include <string_view>
#include <type_traits>

#include "e4m/mqtt_link/bridge_core.hpp"
#include "e4m/mqtt_link/client.hpp"
#include "e4m/mqtt_link/connection.hpp"
#include "e4m/net/naming.hpp"
#include "e4m/net/start.hpp"
#include "e4m/settings/settings.hpp"

struct QueueDefinition;

// Glue: the task that owns a product's bridge and its broker connection.
// Bus handlers and esp-mqtt's task only queue for it, so nothing blocks the
// app loop and the bridge needs no lock.
namespace e4m::mqtt_link {

// Called on the bridge task when sys/set changes a debug switch (runtime
// only). The firmware fans it out: trace stream, logbus level, the REST
// debug state. nullopt = that switch is unchanged.
struct DebugHook {
  void* ctx = nullptr;
  void (*apply)(void* ctx, std::optional<bool> mqtt_log,
                std::optional<bool> trace) = nullptr;
};

struct Deps {
  const settings::Settings* settings = nullptr;  // read under `guard`
  net::SettingsGuard guard;
  DebugHook debug;
};

class BridgeTask : public IClientSink, public ICoreSink, public ISysInfo {
 public:
  // Subscribes to the bus and creates the task. The client runs only while
  // the station is up and `mqtt.host` is set. False on failure.
  bool start(const Deps& deps);

  // REST changed the debug switches: mirror them. Any task.
  void set_debug_flags(bool mqtt_log, bool trace);
  // For a logbus sink: queues one line for debug/log. Any task, never blocks.
  void debug_log_line(std::string_view line);
  bool debug_log_enabled() const { return debug_log_.load(); }
  // Any task: worth queueing a frame of the trace stream at all?
  bool trace_enabled() const { return debug_trace_.load(); }

  // ICoreSink, ISysInfo
  void request_reboot() override;
  void set_debug(std::optional<bool> mqtt_log,
                 std::optional<bool> trace) override;
  SysInfo read() const override;

  // IClientSink (esp-mqtt's task)
  void client_link(uint32_t generation, bool up) override;
  bool client_message(unsigned slot) override;

 protected:
  static constexpr size_t kMaxItem = 64;

  virtual BridgeCore& bridge() = 0;
  // Bridge task, settings locked: hand the settings to the bridge.
  virtual ConfigStatus configure(const settings::Settings& s,
                                 const DeviceFacts& facts) = 0;
  // Once, at start: subscribe to the product's bus events.
  virtual bool subscribe() = 0;
  // Bridge task: a payload queued with post().
  virtual void on_item(uint8_t kind, const void* data) = 0;

  Client& client() { return client_; }
  // Any task: queues a product event for on_item(). Never blocks.
  template <class P>
  void post(uint8_t kind, const P& payload) {
    static_assert(std::is_trivially_copyable_v<P> && sizeof(P) <= kMaxItem);
    post_raw(kind, &payload, sizeof payload);
  }
  template <class P>
  static P item_as(const void* data) {
    P p;
    std::memcpy(static_cast<void*>(&p), data, sizeof p);
    return p;
  }

 private:
  struct Item;
  static constexpr size_t kLogSlots = 8;
  static constexpr size_t kLogLineMax = 160;

  static void task_entry(void* self);
  static void on_net_bus(void* ctx, int32_t id, const void* data, size_t);
  static void on_sys_bus(void* ctx, int32_t id, const void* data, size_t);
  void post_raw(uint8_t kind, const void* data, size_t len);
  void enqueue(const Item& it, uint32_t wait_ms);
  void run();
  void handle(const Item& it);
  void reload_config();
  void manage_client();
  void stop_client();
  void set_link(bool up);
  void drain_log();
  void resync_net_state();
  void report_drops();

  Client client_{*this};  // bridge task only
  QueueDefinition* queue_ = nullptr;
  const settings::Settings* settings_ = nullptr;
  net::SettingsGuard guard_;
  DebugHook debug_hook_;
  DeviceFacts facts_;
  char fw_[33] = {};
  std::atomic<bool> debug_log_{false};
  std::atomic<bool> debug_trace_{false};

  // Bridge task only.
  Connection conn_;
  bool conn_known_ = false;
  bool sta_up_ = false;
  bool link_ = false;
  uint64_t start_due_ = 0;  // no new attempt to start the client before

  // Callbacks that must not log count here; the bridge task reports.
  std::atomic<uint32_t> queue_drops_{0};

  // Any task writes lines, the bridge task reads them.
  std::mutex log_mu_;
  char log_lines_[kLogSlots][kLogLineMax];
  uint8_t log_len_[kLogSlots] = {};
  size_t log_head_ = 0;
  size_t log_count_ = 0;
  std::atomic<bool> log_signalled_{false};
};

}  // namespace e4m::mqtt_link
