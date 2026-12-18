#!/usr/bin/env bash
# The checks of a firmware project: layers, host tests, web UI, languages,
# images, budgets. Run in the project:  ENVS="comfospot" <this script>
# Exits non-zero when any step fails.
set -u
E4X=$(cd "$(dirname "$0")/.." && pwd)
: "${ENVS:?ENVS must list the PlatformIO environments to build}"
command -v pio >/dev/null 2>&1 || export PATH="$HOME/.platformio/penv/bin:$PATH"
failed=0

step() {
  local name=$1
  shift
  echo "==> $name"
  if "$@"; then
    echo "<== $name: ok"
  else
    echo "<== $name: FAILED"
    failed=1
  fi
}

# Every own component is a product one; only `board` may be `platform`. A
# component that also exists in e4x-modules would silently replace it.
check_layers() {
  local rc=0 dir name
  for dir in components/*/; do
    name=$(basename "$dir")
    if ! head -n1 "$dir/README.md" 2>/dev/null | grep -qE '^(platform|product)'; then
      echo "$name: README.md line 1 must start with 'platform' or 'product'"
      rc=1
    fi
    if [ -d "$E4X/components/$name" ]; then
      echo "$name: hides the component of the same name in e4x-modules"
      rc=1
    fi
  done
  return $rc
}

# A boot where every component subscribes (a pending-verify image adds the
# OTA pair) must leave kMinSubscriberHeadroom free slots in the bus table:
# a failed subscribe halts the boot and the bootloader rolls the image back.
# Each bus::subscribe( call site runs at most once per boot (never in a loop).
check_bus_capacity() {
  local hdr cap margin sites
  hdr=$E4X/components/app_events/include/e4m/bus_capacity.hpp
  cap=$(sed -n 's/.*kSubscriberCapacity = \([0-9][0-9]*\);.*/\1/p' "$hdr")
  margin=$(sed -n 's/.*kMinSubscriberHeadroom = \([0-9][0-9]*\);.*/\1/p' "$hdr")
  if [ -z "$cap" ] || [ -z "$margin" ]; then
    echo "cannot read kSubscriberCapacity / kMinSubscriberHeadroom from $hdr"
    return 1
  fi
  sites=$(grep -rhE 'bus::subscribe\(' components main "$E4X/components" \
            --include='*.cpp' --include='*.hpp' |
          grep -vE '^[[:space:]]*//' | grep -oE 'bus::subscribe\(' | wc -l)
  sites=$((sites + 0))
  echo "bus::subscribe call sites: $sites, capacity: $cap, margin: $margin"
  [ "$sites" -le $((cap - margin)) ]
}

# The firmware blob, and the C++ reader against that real file.
web_blob() {
  python3 "$E4X/tools/build_web.py" --out build/web --pack build/web/web.bin \
    >/dev/null || return 1
  E4M_WEB_BLOB="$PWD/build/web/web.bin" \
    pio test -d "$E4X" -e native -f test_api_glue_http
}

# Every shipped language: key coverage, placeholders, length limits, and a
# bundle build within the size budget (cheap, no firmware build).
i18n_all() {
  python3 "$E4X/tools/check_i18n.py" || return 1
  local f l rc=0
  for f in web/i18n/*.json; do
    l=$(basename "$f" .json)
    python3 "$E4X/tools/build_web.py" --lang "$l" --out "build/web-i18n/$l" \
      >/dev/null || { echo "bundle build failed for language $l"; rc=1; }
  done
  return $rc
}

# The shared suites on this project's UI, then its own.
web_tests() {
  local rc=0 d
  for d in "$E4X/test/web" test/web; do
    [ -d "$d" ] || continue
    if ls "$d"/test_*.py >/dev/null 2>&1; then
      PYTHONPATH="$E4X/test/web" python3 -m unittest discover -s "$d" || rc=1
    fi
    if command -v node >/dev/null 2>&1 && [ -f "$d/index.js" ]; then
      node --test "$d" || rc=1
    fi
  done
  return $rc
}

firmware_builds() {
  local e args=""
  for e in $ENVS; do args="$args -e $e"; done
  # shellcheck disable=SC2086
  pio run $args
}

# The header check of POST /api/ota must accept what was just built.
ota_accepts_build() {
  local e chip name
  name=$(sed -n 's/^project(\([A-Za-z0-9_-]*\).*/\1/p' CMakeLists.txt)
  for e in $ENVS; do
    chip=$(sed -n 's/^CONFIG_IDF_FIRMWARE_CHIP_ID=//p' "sdkconfig.$e")
    E4M_FIRMWARE_BIN="$PWD/.pio/build/$e/firmware.bin" \
      E4M_FIRMWARE_PROJECT="$name" E4M_FIRMWARE_CHIP="$((chip))" \
      pio test -d "$E4X" -e native -f test_ota || return 1
  done
}

step "layers" check_layers
step "bus subscriber capacity" check_bus_capacity
step "host tests (pio test -e native)" pio test -e native
step "web blob" web_blob
step "i18n: validate and build every language" i18n_all
step "web tests" web_tests
step "firmware builds ($ENVS)" firmware_builds
step "OTA accepts the built images" ota_accepts_build
# shellcheck disable=SC2086
step "image size vs OTA slot" python3 "$E4X/tools/size_report.py" $ENVS

if [ $failed -ne 0 ]; then
  echo "CHECK FAILED"
  exit 1
fi
echo "CHECK OK"
