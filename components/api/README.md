platform: web server: router, login, config, state, SSE, assets, setup, OTA upload.

## Layout
- `core/`: request router, request guard, login and setup, generic
  `GET`/`PUT` of a settings group (`config_engine`), SSE hub, asset pack.
- `src/`: `esp_http_server`, sockets, the SSE task, platform bus events.
- A firmware implements `IProductApi` (`product_api.hpp`) and hands it to
  `api::start()`. Its web UI is built by `tools/build_web.py`.
