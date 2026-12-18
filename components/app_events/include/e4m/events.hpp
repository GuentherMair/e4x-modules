#pragma once

#include <cstdint>
#include <type_traits>

#include "e4m/types.hpp"

// Platform events: ids and POD payloads. The IDF glue maps each enum to an
// esp_event base. Products declare theirs in their own header and map them
// to a Base::Product* slot (bus.hpp).
namespace e4m {

constexpr unsigned kMaxEventPayload = 96;

enum class SysEvent : int32_t {
  BootDone, RebootReq, FactoryResetReq, ConfigChanged, OtaStateChanged,
  SetupMode, TimeSynced, Rebooting, FactoryResetFailed
};
enum class NetEvent : int32_t { StaUp, StaDown, ApUp, ApDown, Rssi };
enum class MqttEvent : int32_t { Link };
enum class UiEvent : int32_t { BtnSetup, BtnReset };

struct RebootReq { RebootReason reason; };
struct ConfigChanged { ConfigGroup group; };
struct OtaStateChanged { OtaState state; uint8_t percent; };
struct SetupMode { bool active; uint64_t expires_at_us; };
struct TimeSynced { int64_t epoch_s; };
// Posted by the system glue when a planned reboot is scheduled (REST, OTA,
// MQTT, button): consumers flush state (MQTT offline).
struct Rebooting { RebootReason reason; uint32_t delay_ms; };

struct StaUp { uint32_t ip4; int8_t rssi; };  // ip4 in network byte order
struct StaDown { NetDownReason reason; };
struct NetRssi { int8_t rssi; };

struct MqttLink { bool connected; };

template <class T>
inline constexpr bool is_event_payload_v =
    std::is_trivially_copyable_v<T> && sizeof(T) <= kMaxEventPayload;

static_assert(is_event_payload_v<RebootReq>);
static_assert(is_event_payload_v<ConfigChanged>);
static_assert(is_event_payload_v<OtaStateChanged>);
static_assert(is_event_payload_v<SetupMode>);
static_assert(is_event_payload_v<TimeSynced>);
static_assert(is_event_payload_v<Rebooting>);
static_assert(is_event_payload_v<StaUp>);
static_assert(is_event_payload_v<StaDown>);
static_assert(is_event_payload_v<NetRssi>);
static_assert(is_event_payload_v<MqttLink>);

}  // namespace e4m
