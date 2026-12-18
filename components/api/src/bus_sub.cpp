#include "api_internal.hpp"
#include "e4m/bus.hpp"
#include "e4m/events.hpp"
#include "esp_log.h"

namespace e4m::api::detail {
namespace {

// Handlers run on the app loop: copy into the snapshot, wake the SSE task.

void on_net(void*, int32_t id, const void* data, size_t) {
  Snapshot& s = *shared.snapshot;
  switch (static_cast<NetEvent>(id)) {
    case NetEvent::StaUp:
      if (data == nullptr) return;
      s.set_sta_up(bus::payload_as<StaUp>(data).ip4,
                   bus::payload_as<StaUp>(data).rssi);
      break;
    case NetEvent::StaDown:
      s.set_sta_down();
      break;
    case NetEvent::ApUp:
      s.set_ap(true);
      break;
    case NetEvent::ApDown:
      s.set_ap(false);
      break;
    case NetEvent::Rssi:
      if (data == nullptr) return;
      s.set_rssi(bus::payload_as<NetRssi>(data).rssi);
      break;
  }
  sse_mark(kBitNet);
}

void on_mqtt(void*, int32_t id, const void* data, size_t) {
  if (id != static_cast<int32_t>(MqttEvent::Link) || data == nullptr) return;
  shared.snapshot->set_mqtt(bus::payload_as<MqttLink>(data).connected);
  sse_mark(kBitNet);
}

void on_sys(void*, int32_t id, const void* data, size_t) {
  if (id == static_cast<int32_t>(SysEvent::FactoryResetFailed)) {
    sse_mark(kBitReopen);  // no restart follows: streams may open again
    return;
  }
  if (data == nullptr) return;
  Snapshot& s = *shared.snapshot;
  switch (static_cast<SysEvent>(id)) {
    case SysEvent::SetupMode:
      s.set_setup(bus::payload_as<SetupMode>(data).active);
      sse_mark(kBitState);
      break;
    case SysEvent::OtaStateChanged: {
      const OtaStateChanged& o = bus::payload_as<OtaStateChanged>(data);
      s.set_ota(o.state, o.percent);
      sse_mark(kBitOta | kBitState);
      break;
    }
    case SysEvent::ConfigChanged:
      // Needs the settings lock: the SSE task reads them, not this loop.
      if (const ConfigGroup g = bus::payload_as<ConfigChanged>(data).group;
          g == ConfigGroup::Net || g >= ConfigGroup::FirstProduct) {
        sse_mark(kBitConfig);
      }
      break;
    case SysEvent::Rebooting:
      sse_mark(kBitClose);  // flush, final `reboot` frame, close; browsers retry
      break;
    default:
      break;
  }
}

// The 3 s hold. The lockouts live under the api mutex, which this loop must
// not wait for: the SSE task clears them.
void on_ui(void*, int32_t id, const void*, size_t) {
  if (id == static_cast<int32_t>(UiEvent::BtnSetup)) sse_mark(kBitUnlock);
}

}  // namespace

bool subscribe_bus() {
  return shared.product->subscribe() &&
         bus::subscribe(bus::Base::Net, &on_net, nullptr) &&
         bus::subscribe(bus::Base::Mqtt, &on_mqtt, nullptr) &&
         bus::subscribe(bus::Base::Sys, &on_sys, nullptr) &&
         bus::subscribe(bus::Base::Ui, &on_ui, nullptr);
}

}  // namespace e4m::api::detail
