platform: settings engine: schema, defaults, validation, NVS store.

- Engine (platform): `GroupStore<Codec>`, `SettingsSet<Codec...>`, blob
  framing (version + payload + CRC32), `rules.hpp`, ports in `ports.hpp`.
- Platform groups: `group_net.hpp`, `group_mqtt.hpp`, `group_auth.hpp`.
- The product adds its own groups: `e4m/product_settings.hpp` derives
  `Settings` from `PlatformSettings<MyCodec...>`.
