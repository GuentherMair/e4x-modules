# Project memory

## These modules are shared

- Three firmwares use them: `e4m-hvac` (ESP32-S3), `e4z-mvhr` and `e4h-promatic3`
  (both ESP32-C3). The table in `README.md` is the list to keep up to date.
- Before changing a component, a page or a tool here, look at how each of the
  three uses it. Nothing that belongs to one product goes in here.
- A breaking change gets a line in `CHANGELOG.md` saying what a firmware has to
  do.
- This repository is public: no names, addresses or passwords of a private
  network.

## No migration code

- Do not add code whose only purpose is to carry something over from an older
  version, such as a setting that was moved or renamed, or a one-time conversion
  at boot. It is used once and takes flash in every unit of every firmware for
  good.
- Tell the user instead: the changelog says what to enter again, on which page,
  and which default applies until then.
