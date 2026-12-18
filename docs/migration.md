# What moving onto e4x-modules changed

For the reviews of `e4z-mvhr` and `e4m-hvac`. Topics, payloads, Home Assistant
entities, NVS namespaces and OTA project names are the same as before, so units
can be updated over the air.

## Both firmwares

- REST: `tls` in `/api/config/mqtt`, new `/api/config/mqtt/ca`.
- The settings group `mqtt` is written as version 2 the next time it is saved.
  After a rollback the older firmware refuses that record: MQTT stays off until
  the new firmware is back. Nothing is rewritten before the first save.
- The OTA upload accepts only images for the chip it runs on.
- MQTT client that cannot start: it retries every 30 s instead of giving up.

## e4z-mvhr

- New: 12-hour clock option (`clock_12h` in `/api/config/net` and in `sys.time`).

## e4m-hvac

- `mqtt.env_interval_s` is now `env.interval_s` (REST and web UI). The old
  value is not taken over: after the update it is 30 s. Who had another value
  sets it again under Setup > Sensor.
- The heat pump and sensor code is unchanged except for include names.

## Where things went

| Before, in each firmware | Now |
|---|---|
| `components/{app_events,auth,e4m_json,logbus,net,ota,settings,status_led,system,ui_button}` | the same name here |
| `components/api` | `api` here; routes and state of the machine in `product_api` |
| `components/mqtt_bridge` | connection, discovery engine, `sys/*` in `mqtt_link`; topics and entities stay in `mqtt_bridge` |
| `units/local_time` | `units` here; `units/convert` of e4m-hvac in its `product` |
| types, events, tokens, settings groups of the machine | `product` |
| `web/src/app.js`, `app.css`, `index.html` | `web/src/core.*` here, `web/src/product.*` there |
| `web/i18n` | shared strings here, the machine's strings there |
| `tools/` | here, except the mock server, smoke test and vendor downloads of e4m-hvac |

## Review checklist

1. Delete the generated `sdkconfig.<env>` files: they still say "no TLS" and win
   over `sdkconfig.defaults` (the build stops with an error otherwise).
2. `git submodule update --init`, then `tools/check.sh`. So far only its parts
   were run: `pio test -e native`, the web tests, and the images with plain
   ESP-IDF 5.5.3 instead of `pio run`. The first build may update
   `dependencies.lock`.
3. On a device with the previous version: update over the web UI. Wi-Fi, MQTT,
   password and the machine's settings must be unchanged; e4m-hvac: except the
   sensor interval, which is 30 s. Then roll back once with the crash test
   image.
4. MQTT without TLS: the same topics and entities as before.
5. MQTT with TLS: the right CA connects; another CA, a wrong host name and no CA
   must not connect and must say so in the log.
6. Free heap with TLS on: idle, during the handshake, and with three live event
   streams. The budget of e4m-hvac is in its `docs/spec/architecture.md`.
7. Web UI on a phone: Setup > MQTT (switch, port, certificate by paste and by
   file), and one right-to-left language.
