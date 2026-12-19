# Changelog

## 1.0.0 - 2026-12-19

First version, from `e4z-mvhr` and `e4m-hvac`.

- Components, web core, tools, fakes and tests that the firmwares share; product
  contract instead of product names in the shared code.
- MQTT over TLS with a stored CA certificate, in the web UI too. Not yet run
  against a broker.
- Settings group `net` is e4m-hvac's version 4 (12-hour clock). Group `mqtt` is
  version 2 with `tls`; version 1 records of both firmwares are read.
- `net`: policy `ButtonOnly` for the access point.
- `ota`: the image check takes the chip id of the build.
- `status_led`: the link state is called product link. Besides the WS2812 it
  drives a plain RGB LED with common anode: `CONFIG_E4M_STATUS_LED_RGB=y` and
  `product::kLedRgbPins`. It then uses LEDC timer 1 and channels 1 to 3.
  Firmwares with a WS2812 change nothing.
- `app_events`: 40 event subscriber slots instead of 32, so the check allows 36
  `bus::subscribe` calls.
