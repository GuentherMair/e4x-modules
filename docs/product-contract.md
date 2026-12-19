# Product contract

The modules include five headers that only the firmware can write. They live in
its component `product`; `test/demo/product` is a working example. A missing
name is a compile error, never a silent default.

| Header | Content |
|---|---|
| `e4m/product.hpp` | identity, pins, access point policy |
| `e4m/product_events.hpp` | the firmware's types, events and commands |
| `e4m/product_latest.hpp` | which events the bus may collapse to the newest |
| `e4m/product_settings.hpp` | `class Settings` with the firmware's own groups |
| `e4m/product_rtos.hpp` | optional: the firmware's own task priorities, stacks |

## `e4m/product.hpp`

| Constant | Meaning | After units are deployed |
|---|---|---|
| `kNamePrefix` | default host name and access point: `<prefix>-a1b2c3` | never change |
| `kNvsNamespace` | NVS namespace of all settings and the CA certificate | never change |
| `kExtraNvsNamespaces` | further namespaces a factory reset erases | may grow |
| `kBaseTopic` | default MQTT base topic, may contain `{host}` | changes new units only |
| `kDeviceIdPrefix` | Home Assistant device id | never change |
| `kManufacturer`, `kModel` | Home Assistant device page | free |
| `kTraceName` | name of the debug stream in `PUT /api/debug` | REST contract |
| `kButtonPin`, `kLedPin` | GPIO, `-1` = not fitted | per board |
| `kLedRgbPins` | GPIOs of red, green, blue; replaces `kLedPin` with `CONFIG_E4M_STATUS_LED_RGB` | per board |
| `kApFallback` | `WhenOffline` or `ButtonOnly` | free |

`ButtonOnly`: once an admin password is set, the access point opens only after
holding the button, never because the Wi-Fi is down. Meant for firmwares that
open doors.

The CMake project name is the second fixed name: OTA accepts only images that
carry it.

## Events and settings

- Event bases: specialise `bus::base_of<MyEvent>()` to `Base::Product0` ...
  `Product3`. Payloads must be plain data (`is_event_payload_v`).
- Settings groups: `product_group(0)`, `product_group(1)`, ... as `kGroup`,
  a short unused `kKey`, and a `kVersion` that grows with every new field.
- `Settings` derives from `PlatformSettings<MyCodec...>`.

## REST

A component (by convention `product_api`) implements `api::IProductApi`
(`e4m/api/product_api.hpp`) and main passes it in `api::Deps::product`:

| Method | Does |
|---|---|
| `routes()` | the firmware's routes as one `RouteGroup` |
| `write_state(w)` | its members of `GET /api/state`; `net` and `sys` follow |
| `subscribe()` | subscribes to the firmware's events, once |
| `publish(hub, bits)` | live events for what `mark_product(bits)` announced |
| `on_config()` | a settings group was saved |

Bus handlers copy the value and call `mark_product(bits)`, `mark_state()` for the
whole document, or `cmd_done(id, ok, reason)`. Config groups need only a small
struct for `config_get` / `config_put` (`config_engine.hpp`).

## MQTT

A component (by convention `mqtt_bridge`) derives two classes:

- `mqtt_link::BridgeCore`, pure: its topics (`CoreTopics::build_all`), command
  topics, `on_command()`, its retained states (`StateTopic<T>`) and the entity
  catalog. Life cycle, results, `sys/*`, `debug/*` and discovery are in the base.
- `mqtt_link::BridgeTask`, glue: `configure()` from the settings, `subscribe()`,
  and `on_item()` for what its bus handlers queued with `post()`. Connection,
  TLS, Wi-Fi state, configuration changes and the debug stream are in the base.

## Web UI

`web/src/product.js` fills the object `PRODUCT` (icon, command route, menu
entries, routes; see the top of `core.js`), adds pages to `VIEWS`, forms to
`DEFS`, live events to `handlers` and ends with `boot();`. Optional:
`helpers*.js` for pure functions (tested with node), `product.css`,
`icons.svg`. `web/i18n/en.json` holds its strings, and one file per language it
offers; a language needs both tables.

## Bus

`bus_capacity.hpp` limits the subscribers of all components together;
`project_check.sh` counts the `bus::subscribe` calls.

## Lock order

`api -> settings -> system -> logbus`. Never take an earlier one while holding
a later one.
