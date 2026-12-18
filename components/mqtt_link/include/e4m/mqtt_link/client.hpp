#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>

#include "e4m/mqtt_link/connection.hpp"
#include "e4m/mqtt_link/rx_assembler.hpp"
#include "e4m/mqtt_link/transport.hpp"

struct esp_mqtt_client;

// Glue: esp-mqtt behind ITransport, with or without TLS. One owner task calls
// everything; esp-mqtt's own task only hands events over through the sink.
namespace e4m::mqtt_link {

// Called on esp-mqtt's task: queue for the owner task and return.
class IClientSink {
 public:
  virtual ~IClientSink() = default;
  // A wake-up with the new state. Losing one is repaired by Client::link().
  virtual void client_link(uint32_t generation, bool up) = 0;
  // A message waits in `slot`: the owner reads message(slot), then calls
  // release(slot). False = not queued, the message is dropped.
  virtual bool client_message(unsigned slot) = 0;
};

class Client final : public ITransport {
 public:
  static constexpr unsigned kRxSlots = 2;

  explicit Client(IClientSink& sink) : sink_(sink) {}

  // Connects in the background and keeps retrying. False when the parameters
  // do not fit, or when TLS has nothing to check the broker against: it never
  // falls back to an unchecked or a plain connection.
  bool start(const Connection& c, const Lwt& lwt);
  void stop();
  bool running() const { return client_ != nullptr; }

  // The owner's view of the link; publish() and subscribe() need it up.
  void set_up(bool up) { up_ = up; }
  bool publish(std::string_view topic, std::string_view payload, uint8_t qos,
               bool retain) override;
  bool subscribe(std::string_view topic, uint8_t qos) override;

  uint32_t generation() const { return gen_.load(); }
  // What esp-mqtt's task saw last; nullopt before the first event.
  std::optional<bool> link() const;

  RxAssembler& message(unsigned slot) { return rx_[slot % kRxSlots]; }
  void release(unsigned slot);
  uint32_t take_rx_dropped() { return rx_dropped_.exchange(0); }

  // The socket errors of an announced restart are expected: mutes them.
  void mute_transport_logs(bool mute);

  // esp-mqtt's task.
  void on_event(uint32_t gen, int32_t id, void* data);

 private:
  void on_data(const void* event);

  IClientSink& sink_;
  esp_mqtt_client* client_ = nullptr;
  bool up_ = false;
  std::unique_ptr<char[]> ca_;  // esp-mqtt keeps the pointer, not a copy

  std::atomic<uint32_t> gen_{0};
  // Generation << 1 | up, written on every CONNECTED/DISCONNECTED.
  std::atomic<uint64_t> link_word_{0};

  // esp-mqtt's task fills a slot, the owner empties it.
  RxAssembler rx_[kRxSlots];
  std::atomic<bool> rx_busy_[kRxSlots] = {};
  int rx_cur_ = -1;
  std::atomic<uint32_t> rx_dropped_{0};

  bool muted_ = false;
  uint8_t muted_levels_[3] = {};
};

}  // namespace e4m::mqtt_link
