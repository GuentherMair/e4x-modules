#pragma once

#include <vector>

#include "e4m/api/config_engine.hpp"
#include "e4m/api/json_util.hpp"
#include "e4m/api/platform_state.hpp"
#include "e4m/api/router.hpp"
#include "e4m/product_events.hpp"
#include "e4m/settings/settings.hpp"

// The routes of the demo firmware: what a product adds to the platform's.
namespace apitest {

using namespace e4m;

struct DemoState final : api::IStateWriter {
  api::NetSnapshot net;
  api::SysSnapshot sys;
  void write(json::Writer& w) override {
    w.begin_object();
    w.key("demo").value(true);
    w.key("net");
    api::write_net(w, net);
    w.key("sys");
    api::write_sys(w, sys);
    w.end_object();
  }
};

struct DemoApi {
  settings::Settings* settings = nullptr;
  std::vector<DemoSetCmd> cmds;
  bool ready = true;
  size_t total() const { return cmds.size(); }

  static DemoApi& self(const api::HandlerArgs& a) {
    return *static_cast<DemoApi*>(a.ctx);
  }
  static void demo_post(const api::HandlerArgs& a, api::Response& r) {
    json::Document doc;
    if (!api::parse_json_object(a.req, doc, r)) return;
    DemoSetCmd cmd{};
    cmd.cmd_id = 42;
    cmd.origin = CmdOrigin::Rest;
    char buf[8];
    std::string_view power;
    const api::Get gp =
        api::get_string(doc.root(), "power", buf, sizeof buf, power);
    if (gp == api::Get::Ok && (power == "on" || power == "off")) {
      cmd.patch.power = power == "on" ? Power::On : Power::Off;
    } else if (gp != api::Get::Absent) {
      return api::respond_error(r, api::Err::Invalid, "power");
    }
    int32_t speed = 0;
    const api::Get gs = api::get_int32(doc.root(), "speed", speed);
    if (gs == api::Get::Ok && (speed < 0 || speed > 4)) {
      return api::respond_error(r, api::Err::Range, "speed");
    }
    if (gs == api::Get::Ok) cmd.patch.speed = static_cast<uint8_t>(speed);
    if (cmd.patch.empty()) return api::respond_error(r, api::Err::Invalid);
    if (!self(a).ready) return api::respond_error(r, api::Err::NotReady);
    self(a).cmds.push_back(cmd);
    auto w = r.json_writer();
    w.begin_object().key("id").value(cmd.cmd_id).end_object();
    api::respond_json(r, 202, w);
  }

  struct Config {
    using Codec = settings::DemoCodec;
    static bool parse(const json::Value& o, api::Scratch&, Codec::Patch& p,
                      api::Fail& f) {
      return api::read_opt_bool(o, "enabled", p.enabled, f) &&
             api::read_opt_int32(o, "level", p.level, f);
    }
    static void write(json::Writer& w, const settings::DemoSettings& v) {
      w.begin_object();
      w.key("enabled").value(v.enabled);
      w.key("level").value(static_cast<uint64_t>(v.level));
      w.end_object();
    }
  };
  static void config_get(const api::HandlerArgs& a, api::Response& r) {
    api::config_get<Config>(*self(a).settings, r);
  }
  static void config_put(const api::HandlerArgs& a, api::Response& r) {
    api::config_put<Config>(*self(a).settings, a.req, r);
  }

  api::RouteGroup routes() {
    using api::AuthClass;
    using api::BodyMode;
    using api::Method;
    using api::RouteKind;
    static const api::Route kRoutes[] = {
        {Method::Post, "/api/demo", AuthClass::Session, RouteKind::Handler,
         BodyMode::Json, &demo_post},
        {Method::Get, "/api/config/demo", AuthClass::Session,
         RouteKind::Handler, BodyMode::None, &config_get},
        {Method::Put, "/api/config/demo", AuthClass::Session,
         RouteKind::Handler, BodyMode::Json, &config_put},
    };
    return {kRoutes, sizeof kRoutes / sizeof kRoutes[0], this};
  }
};

}  // namespace apitest
