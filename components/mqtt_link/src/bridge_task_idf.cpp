#include "e4m/mqtt_link/bridge_task.hpp"

#include <algorithm>

#include "e4m/bus.hpp"
#include "e4m/events.hpp"
#include "e4m/mqtt_link/ca_store.hpp"
#include "e4m/rtos.hpp"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

namespace e4m::mqtt_link {
namespace {

const char* const kTag = "mqtt_br";

constexpr size_t kQueueDepth = 48;
// A dropped NET_* event is repaired by comparing with the netif this often.
constexpr uint64_t kNetResyncUs = 5ull * 1000 * 1000;
// A dropped Link event is repaired by comparing with the esp-mqtt state.
constexpr uint64_t kLinkPollUs = 1ull * 1000 * 1000;
constexpr uint64_t kStartRetryUs = 30ull * 1000 * 1000;
constexpr uint32_t kPostWaitMs = 20;

enum class K : uint8_t {
  Link,           // flag = connected, arg = client generation
  Rx,             // arg = slot
  Product,        // flag = the product's kind
  NetUp,
  NetDown,
  Rssi,
  Config,
  DebugFlags,     // flag bit0 = mqtt_log, bit1 = trace
  LogReady,
  Rebooting,
  RebootCancelled,
  Time,
};

struct TimeSync {
  int64_t epoch_s;
  uint64_t at_us;
};

const char* reset_token() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power_on";
    case ESP_RST_EXT: return "external";
    case ESP_RST_SW: return "software";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT: return "int_wdt";
    case ESP_RST_TASK_WDT: return "task_wdt";
    case ESP_RST_WDT: return "wdt";
    case ESP_RST_DEEPSLEEP: return "deep_sleep";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_SDIO: return "sdio";
    case ESP_RST_USB: return "usb";
    case ESP_RST_JTAG: return "jtag";
    case ESP_RST_EFUSE: return "efuse";
    case ESP_RST_PWR_GLITCH: return "power_glitch";
    case ESP_RST_CPU_LOCKUP: return "cpu_lockup";
    default: return "unknown";
  }
}

uint64_t now_us() { return static_cast<uint64_t>(esp_timer_get_time()); }

TickType_t wait_ticks(uint64_t due, uint64_t now) {
  if (due == UINT64_MAX) return portMAX_DELAY;
  if (due <= now) return 1;  // yield between publishes, one per turn
  const uint64_t ms = std::min<uint64_t>((due - now + 999) / 1000, 3600000);
  return pdMS_TO_TICKS(ms) > 0 ? pdMS_TO_TICKS(ms) : 1;
}

}  // namespace

struct BridgeTask::Item {
  K kind;
  uint8_t flag;
  uint32_t arg;
  alignas(8) unsigned char data[kMaxItem];

  static Item of(K kind) {
    Item it = {};
    it.kind = kind;
    return it;
  }
  template <class P>
  static Item with(K kind, const P& payload) {
    static_assert(sizeof(P) <= kMaxItem);
    Item it = of(kind);
    std::memcpy(it.data, &payload, sizeof payload);
    return it;
  }
};

// ---- start -----------------------------------------------------------------

bool BridgeTask::start(const Deps& deps) {
  if (queue_ != nullptr) return true;
  if (deps.settings == nullptr) {
    ESP_LOGE(kTag, "no settings");
    return false;
  }
  settings_ = deps.settings;
  guard_ = deps.guard;
  debug_hook_ = deps.debug;
  if (!bus::init()) return false;

  uint8_t raw[6] = {};
  if (esp_read_mac(raw, ESP_MAC_WIFI_STA) != ESP_OK) {
    ESP_LOGE(kTag, "cannot read the MAC");
    return false;
  }
  std::copy(raw, raw + 6, facts_.mac.begin());
  std::strncpy(fw_, esp_app_get_description()->version, sizeof fw_ - 1);
  facts_.fw_version = fw_;

  queue_ = xQueueCreate(kQueueDepth, sizeof(Item));
  if (queue_ == nullptr) return false;
  if (!subscribe() ||
      !bus::subscribe(bus::Base::Net, &BridgeTask::on_net_bus, this) ||
      !bus::subscribe(bus::Base::Sys, &BridgeTask::on_sys_bus, this)) {
    ESP_LOGE(kTag, "bus subscribe failed");
    return false;
  }
  if (xTaskCreate(&BridgeTask::task_entry, "mqtt_br", rtos::kStackMqttBridge,
                  this, rtos::kPrioMqttBridge, nullptr) != pdPASS) {
    ESP_LOGE(kTag, "bridge task not created");
    return false;
  }
  return true;
}

void BridgeTask::task_entry(void* self) {
  static_cast<BridgeTask*>(self)->run();
}

// ---- other tasks: queue and return -----------------------------------------

void BridgeTask::enqueue(const Item& it, uint32_t wait_ms) {
  if (xQueueSend(queue_, &it, pdMS_TO_TICKS(wait_ms)) != pdTRUE) {
    queue_drops_.fetch_add(1);
  }
}

void BridgeTask::post_raw(uint8_t kind, const void* data, size_t len) {
  Item it = Item::of(K::Product);
  it.flag = kind;
  std::memcpy(it.data, data, len);
  enqueue(it, 0);
}

void BridgeTask::client_link(uint32_t generation, bool up) {
  Item it = Item::of(K::Link);  // losing it is repaired by Client::link()
  it.flag = up ? 1 : 0;
  it.arg = generation;
  enqueue(it, 0);
}

bool BridgeTask::client_message(unsigned slot) {
  Item it = Item::of(K::Rx);
  it.arg = slot;
  return xQueueSend(queue_, &it, pdMS_TO_TICKS(kPostWaitMs)) == pdTRUE;
}

void BridgeTask::on_net_bus(void* ctx, int32_t id, const void* data, size_t) {
  auto* self = static_cast<BridgeTask*>(ctx);
  switch (static_cast<NetEvent>(id)) {
    case NetEvent::StaUp:
      if (data == nullptr) return;
      self->enqueue(Item::with(K::NetUp, bus::payload_as<StaUp>(data)), 0);
      break;
    case NetEvent::StaDown:
      self->enqueue(Item::of(K::NetDown), 0);
      break;
    case NetEvent::Rssi:
      if (data == nullptr) return;
      self->enqueue(Item::with(K::Rssi, bus::payload_as<NetRssi>(data)), 0);
      break;
    case NetEvent::ApUp:
    case NetEvent::ApDown:
      break;
  }
}

void BridgeTask::on_sys_bus(void* ctx, int32_t id, const void* data, size_t) {
  auto* self = static_cast<BridgeTask*>(ctx);
  if (id == static_cast<int32_t>(SysEvent::FactoryResetFailed)) {
    // No payload: the announced restart will not come.
    self->enqueue(Item::of(K::RebootCancelled), 0);
    return;
  }
  if (data == nullptr) return;
  if (id == static_cast<int32_t>(SysEvent::ConfigChanged)) {
    if (bus::payload_as<ConfigChanged>(data).group != ConfigGroup::Auth) {
      self->enqueue(Item::of(K::Config), 0);
    }
  } else if (id == static_cast<int32_t>(SysEvent::Rebooting)) {
    self->enqueue(Item::of(K::Rebooting), 0);
  } else if (id == static_cast<int32_t>(SysEvent::TimeSynced)) {
    const TimeSync t{bus::payload_as<TimeSynced>(data).epoch_s, now_us()};
    self->enqueue(Item::with(K::Time, t), 0);
  }
}

void BridgeTask::set_debug_flags(bool mqtt_log, bool trace) {
  debug_log_.store(mqtt_log);
  debug_trace_.store(trace);
  if (queue_ == nullptr) return;
  Item it = Item::of(K::DebugFlags);
  it.flag = static_cast<uint8_t>((mqtt_log ? 1 : 0) | (trace ? 2 : 0));
  enqueue(it, 5);
}

void BridgeTask::debug_log_line(std::string_view line) {
  if (queue_ == nullptr || !debug_log_.load()) return;
  {
    std::lock_guard<std::mutex> g(log_mu_);
    if (log_count_ == kLogSlots) {  // drop the oldest
      log_head_ = (log_head_ + 1) % kLogSlots;
      --log_count_;
    }
    const size_t slot = (log_head_ + log_count_) % kLogSlots;
    const size_t n = std::min(line.size(), kLogLineMax);
    std::memcpy(log_lines_[slot], line.data(), n);
    log_len_[slot] = static_cast<uint8_t>(n);
    ++log_count_;
  }
  if (!log_signalled_.exchange(true)) {
    const Item it = Item::of(K::LogReady);
    if (xQueueSend(queue_, &it, 0) != pdTRUE) log_signalled_.store(false);
  }
}

// ---- bridge task: what sys/set asks for ------------------------------------

void BridgeTask::request_reboot() {
  if (!bus::post(SysEvent::RebootReq, RebootReq{RebootReason::Mqtt},
                 kPostWaitMs)) {
    ESP_LOGW(kTag, "reboot request not delivered (bus full)");
  }
}

void BridgeTask::set_debug(std::optional<bool> mqtt_log,
                           std::optional<bool> trace) {
  if (mqtt_log) debug_log_.store(*mqtt_log);
  if (trace) debug_trace_.store(*trace);
  if (debug_hook_.apply != nullptr) {
    debug_hook_.apply(debug_hook_.ctx, mqtt_log, trace);
  }
}

SysInfo BridgeTask::read() const {
  SysInfo si;
  si.heap_free = esp_get_free_heap_size();
  si.reset = reset_token();
  return si;
}

// ---- bridge task -----------------------------------------------------------

void BridgeTask::drain_log() {
  log_signalled_.store(false);
  for (;;) {
    char line[kLogLineMax];
    size_t n = 0;
    {
      std::lock_guard<std::mutex> g(log_mu_);
      if (log_count_ == 0) return;
      n = log_len_[log_head_];
      std::memcpy(line, log_lines_[log_head_], n);
      log_head_ = (log_head_ + 1) % kLogSlots;
      --log_count_;
    }
    bridge().on_debug_log(std::string_view(line, n));
  }
}

void BridgeTask::handle(const Item& it) {
  switch (it.kind) {
    case K::Link:
      if (it.arg == client_.generation()) set_link(it.flag != 0);
      break;
    case K::Rx: {
      const RxAssembler& a = client_.message(it.arg);
      bridge().on_message(a.topic(), a.payload(), a.retained());
      client_.release(it.arg);
      break;
    }
    case K::Product:
      on_item(it.flag, it.data);
      break;
    case K::NetUp: {
      const StaUp up = item_as<StaUp>(it.data);
      sta_up_ = true;
      bridge().on_net_up(up.ip4, up.rssi);
      break;
    }
    case K::NetDown:
      sta_up_ = false;
      bridge().on_net_down();
      break;
    case K::Rssi:
      bridge().on_rssi(item_as<NetRssi>(it.data).rssi);
      break;
    case K::Config:
      reload_config();
      break;
    case K::DebugFlags:
      bridge().set_debug_flags((it.flag & 1) != 0, (it.flag & 2) != 0);
      break;
    case K::LogReady:
      drain_log();
      break;
    case K::Rebooting:
      // The restart fires at least 500 ms from now: the client flushes the
      // retained `offline` in that time. Publishing happens in tick().
      bridge().on_rebooting();
      ESP_LOGI(kTag,
               "reboot announced: publishing offline, transport errors muted");
      client_.mute_transport_logs(true);
      break;
    case K::RebootCancelled:
      bridge().on_reboot_cancelled();
      client_.mute_transport_logs(false);
      ESP_LOGW(kTag, "the restart did not happen: back online");
      break;
    case K::Time: {
      const TimeSync t = item_as<TimeSync>(it.data);
      bridge().on_time_synced(t.epoch_s, t.at_us);
      break;
    }
  }
}

void BridgeTask::reload_config() {
  const uint32_t ca_tag = ca::tag();
  if (guard_.lock) guard_.lock(guard_.ctx);
  const ConfigStatus st = configure(*settings_, facts_);
  Connection fresh = make_connection(
      settings_->mqtt(),
      net::effective_hostname(settings_->net().hostname.view(), facts_.mac)
          .view(),
      ca_tag);
  if (guard_.unlock) guard_.unlock(guard_.ctx);
  if (st != ConfigStatus::Ok) {
    ESP_LOGW(kTag, "bridge config: status %d", static_cast<int>(st));
  }
  if (conn_known_ && fresh != conn_ && client_.running()) {
    ESP_LOGI(kTag, "broker settings changed, restarting the client");
    stop_client();
  }
  conn_.wipe();
  conn_ = fresh;
  conn_known_ = true;
  start_due_ = 0;
  fresh.wipe();
}

void BridgeTask::set_link(bool up) {
  if (up == link_) return;
  link_ = up;
  client_.set_up(up);
  bridge().on_link(up);
  ESP_LOGI(kTag, "broker %s", up ? "connected" : "disconnected");
  if (!bus::post(MqttEvent::Link, MqttLink{up}, bus::kCriticalWaitMs)) {
    ESP_LOGW(kTag, "mqtt link event dropped");
  }
}

void BridgeTask::stop_client() {
  if (!client_.running()) return;
  client_.stop();
  set_link(false);
}

void BridgeTask::manage_client() {
  BridgeCore& b = bridge();
  const bool want = sta_up_ && conn_known_ && conn_.wanted() && b.valid();
  if (client_.running() && (!want || b.reconnect_required())) stop_client();
  // A start can fail for lack of memory or, with TLS, of a certificate.
  if (!client_.running() && want && now_us() >= start_due_ &&
      !client_.start(conn_, b.lwt())) {
    start_due_ = now_us() + kStartRetryUs;
  }
}

// Late start, or a lost NET_* event: the netif is the truth about STA.
void BridgeTask::resync_net_state() {
  esp_netif_t* sta = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
  esp_netif_ip_info_t ip = {};
  const bool up = sta != nullptr &&
                  esp_netif_get_ip_info(sta, &ip) == ESP_OK && ip.ip.addr != 0;
  if (up && !sta_up_) {
    wifi_ap_record_t ap = {};
    const int8_t rssi =
        esp_wifi_sta_get_ap_info(&ap) == ESP_OK ? ap.rssi : int8_t{0};
    sta_up_ = true;
    bridge().on_net_up(ip.ip.addr, rssi);
  } else if (!up && sta_up_) {
    sta_up_ = false;
    bridge().on_net_down();
  }
}

void BridgeTask::report_drops() {
  const uint32_t q = queue_drops_.exchange(0);
  const uint32_t rx = client_.take_rx_dropped();
  if (q != 0 || rx != 0) {
    ESP_LOGW(kTag, "dropped: %u queued items, %u inbound messages",
             static_cast<unsigned>(q), static_cast<unsigned>(rx));
  }
  // Rate limited by the bridge; the payload itself is never logged.
  const uint32_t big = bridge().take_oversize_notice(
      static_cast<uint64_t>(esp_timer_get_time()));
  if (big != 0) {
    ESP_LOGW(kTag, "dropped %u command payloads over %u bytes",
             static_cast<unsigned>(big),
             static_cast<unsigned>(kMaxCommandBytes));
  }
}

void BridgeTask::run() {
  reload_config();
  resync_net_state();
  uint64_t resync_due = now_us() + kNetResyncUs;
  uint64_t link_due = now_us() + kLinkPollUs;
  bool stack_warned = false;
  for (;;) {
    const uint64_t due =
        std::min({bridge().next_due_us(), resync_due, link_due});
    Item it;
    if (xQueueReceive(queue_, &it, wait_ticks(due, now_us())) == pdTRUE) {
      handle(it);
      while (xQueueReceive(queue_, &it, 0) == pdTRUE) handle(it);
    }
    if (now_us() >= resync_due) {
      resync_due = now_us() + kNetResyncUs;
      resync_net_state();
    }
    if (now_us() >= link_due) {
      link_due = now_us() + kLinkPollUs;
      if (const auto up = client_.link()) set_link(*up);
    }
    report_drops();
    manage_client();
    bridge().tick(now_us());
    if (!stack_warned && uxTaskGetStackHighWaterMark(nullptr) < 768) {
      stack_warned = true;
      ESP_LOGW(kTag, "bridge stack low: %u bytes never used",
               static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    }
  }
}

}  // namespace e4m::mqtt_link
