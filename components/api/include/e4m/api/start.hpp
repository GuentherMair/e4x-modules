#pragma once

#include <string_view>

#include "e4m/api/ota_upload.hpp"
#include "e4m/api/ports.hpp"
#include "e4m/api/product_api.hpp"
#include "e4m/auth/lockout.hpp"
#include "e4m/auth/ports.hpp"
#include "e4m/auth/session.hpp"
#include "e4m/net/start.hpp"
#include "e4m/settings/settings.hpp"

// Glue entry point of the api component: esp_http_server on port 80 with ONE
// wildcard handler per method, the SSE task, embedded gzip assets. The
// router, sessions and settings are single-owner cores: every call into
// Api::handle runs under one mutex and under `guard`.
namespace e4m::api {

// Applies runtime-only debug switches outside the api: the product's trace
// stream, the logbus level, the MQTT bridge. Called after the REST state
// was updated, on the httpd task, WITH the settings lock held (inside the
// request): the hook must not take it again.
struct DebugHook {
  void* ctx = nullptr;
  void (*apply)(void* ctx, const DebugPatch& patch) = nullptr;
};

struct Deps {
  settings::Settings* settings = nullptr;  // REST handlers write it
  net::SettingsGuard guard;                // held while a request runs
  net::INetControl* net = nullptr;         // net::control()
  auth::SessionTable* sessions = nullptr;
  auth::LoginGuard* login_guard = nullptr;
  auth::ICrypto* crypto = nullptr;
  auth::IRandom* random = nullptr;
  ILogSource* logs = nullptr;  // e.g. BusLogSource; null = always empty
  OtaUpload* ota = nullptr;    // null: POST /api/ota answers 503
  IProductApi* product = nullptr;
  DebugHook debug;
  std::string_view lang;  // UI language; empty: the one the web blob has
};

// Call BEFORE net::start() (net::control() works until then): its first
// events (AP up, setup mode) come within milliseconds. Subscribes to the NET,
// MQTT, SYS and UI events and lets the product subscribe to its own. False on
// any setup failure.
bool start(const Deps& deps);

// Reboot / factory-reset requests over system::request_*: one coordinator
// for the whole firmware. For the OtaUpload built by main.
ISystemControl& system_control();

// A debug switch was changed outside REST (MQTT sys/set): mirror it into the
// state PUT /api/debug reports. Does not call the DebugHook.
void mirror_debug(const DebugPatch& patch);

}  // namespace e4m::api
