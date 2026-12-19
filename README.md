# e4x-modules

Shared parts of my ESP32 home automation firmwares: Wi-Fi setup, settings,
login, REST, MQTT (optionally over TLS), OTA, logging, the core of the web UI,
and the tools that build and check them. A firmware adds its own hardware, data
model, topics and pages.

## Who uses it

| Firmware | Chip | What it controls | Does not use |
|---|---|---|---|
| `e4m-hvac` | ESP32-S3 | Mitsubishi heat pump, over CN105 | - |
| `e4z-mvhr` | ESP32-C3 | Zehnder ComfoSpot 50 fresh-air unit | `status_led` |
| `e4h-promatic3` | ESP32-C3 | Hörmann ProMatic 3 garage door motor | - |

A change here reaches each of them as soon as its pointer moves. So a change has
to suit all three, and a new firmware is added to this table. Which commit each
one uses: `git ls-tree HEAD e4x-modules` in the firmware.

## What is in it

| Component | What it does |
|---|---|
| `app_events` | event bus, platform events, task priorities, token tables |
| `settings` | versioned settings in NVS; groups `net`, `mqtt`, `auth` |
| `net` | Wi-Fi station, setup access point, captive DNS, mDNS, time |
| `auth` | password hash, sessions, lockout, CSRF rule |
| `api` | web server, router, login and config routes, live events, assets |
| `mqtt_link` | broker connection, TLS, CA certificate, bridge task, `sys/*` topics, Home Assistant discovery |
| `ota` | image checks, upload, rollback |
| `system` | reboot, factory reset, safe mode |
| `logbus`, `e4m_json`, `units` | log ring, JSON, local time |
| `ui_button`, `status_led` | button, RGB status LED |

| Directory | What it holds |
|---|---|
| `web/` | pages every firmware has, their strings in 30 languages |
| `tools/` | web build, language check, partition and size report, host test runner, `project_check.sh` |
| `test/` | host tests, fakes the firmwares use too, web tests, a demo firmware |

Every component has a pure half (`core/`, tested on the host) and, where
needed, a thin ESP-IDF half (`src/`). Namespace and include prefix are `e4m`.

## Use it in a firmware

It is a git submodule in the root of the firmware:

```
git submodule add ../e4x-modules.git e4x-modules
```

The address is relative, so the firmware finds it on the server it was cloned
from itself. Then:

1. Root `CMakeLists.txt`, before `project.cmake`:

   ```cmake
   list(APPEND EXTRA_COMPONENT_DIRS
        ${CMAKE_CURRENT_LIST_DIR}/e4x-modules/components)
   ```
2. `platformio.ini`: `extra_scripts = pre:e4x-modules/tools/pio_web.py`, and for
   the host tests `lib_extra_dirs = components, e4x-modules/components` and
   `-I e4x-modules/test/fakes`.
3. Own components start with
   `include(${CMAKE_CURRENT_LIST_DIR}/../../e4x-modules/cmake/e4m.cmake)`.
4. A component `product` as in
   [docs/product-contract.md](docs/product-contract.md). `test/demo` and
   `test/demo_app` are a complete small example.
5. For TLS, the lines of [docs/mqtt-tls.md](docs/mqtt-tls.md) in
   `sdkconfig.defaults`.
6. `tools/check.sh`:

   ```
   cd "$(dirname "$0")/.." || exit 1
   ENVS="<PlatformIO environments>" exec e4x-modules/tools/project_check.sh
   ```

## Working with the submodule

A firmware records the commit it was built and tested with. Nothing changes
there until somebody moves that pointer.

| Task | Commands, in the firmware |
|---|---|
| after clone or pull | `git submodule update --init` |
| take a newer version | `git -C e4x-modules fetch`, `git -C e4x-modules checkout <tag or commit>`, `tools/check.sh`, `git add e4x-modules`, commit |
| change a module | branch in `e4x-modules/`, `tools/check.sh` in both, push it there first, then commit the new pointer |

Push `e4x-modules` before the firmware: a pointer to a commit that is not on the
server breaks every other checkout. `git config push.recurseSubmodules check`
refuses such a push.

A breaking change (a seam of the product contract, a REST field, a settings
layout) gets a line in `CHANGELOG.md` saying what a firmware has to do, and a new
tag.

## Checks

```
tools/check.sh                     # layers, host tests, web tests, demo image if ESP-IDF is loaded
tools/host_tests.sh test_net       # one suite, no PlatformIO needed
```

ESP-IDF 5.5.3 (PlatformIO `espressif32@6.13.0`), C++17. License:
LGPL-2.1-or-later, see [COPYRIGHT](COPYRIGHT).
