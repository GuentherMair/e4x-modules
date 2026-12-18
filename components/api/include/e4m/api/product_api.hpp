#pragma once

#include <cstdint>
#include <string_view>

#include "e4m/api/router.hpp"
#include "e4m/api/sse.hpp"
#include "e4m/json/json.hpp"

// What a firmware adds to the web server.
namespace e4m::api {

class IProductApi {
 public:
  virtual ~IProductApi() = default;
  // Its REST routes; the context behind them lives as long as this object.
  virtual RouteGroup routes() = 0;
  // Its members of GET /api/state and of the `state` event; `net` and `sys`
  // follow. Called from the httpd and the SSE task: copy under a lock.
  virtual void write_state(json::Writer& w) = 0;
  // SSE task: publish the events of the bits given to mark_product().
  virtual void publish(SseHub& hub, uint32_t bits) = 0;
  // Once, at start: subscribe to the product's bus events.
  virtual bool subscribe() = 0;
  // SSE task, settings lock held: group `net` or one of the product changed.
  // The `state` event follows.
  virtual void on_config() {}
};

// Glue, any task, never blocks. Up to 8 product bits.
void mark_product(uint32_t bits);
// Something in write_state() changed that has no event of its own.
void mark_state();
// The result of a command, for the `cmd` event. `error` is static text.
void cmd_done(uint32_t id, bool ok, std::string_view error);
// Ids count up from 1 for REST; MQTT ids live above 0x80000000.
uint32_t next_cmd_id();

}  // namespace e4m::api
