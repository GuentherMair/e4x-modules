#!/usr/bin/env bash
# Layers, host tests, web tests and, with ESP-IDF loaded, the demo image.
# Exits non-zero when any step fails. Run from anywhere.
set -u
cd "$(dirname "$0")/.." || exit 1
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

# Nothing here may know a product: no product words outside comments, and
# every README names the component a platform one.
check_layers() {
  local rc=0 dir
  for dir in components/*/; do
    if ! head -n1 "$dir/README.md" 2>/dev/null | grep -q '^platform'; then
      echo "$dir: README.md line 1 must start with 'platform'"
      rc=1
    fi
  done
  if grep -rniE 'hvac|mvhr|garage|comfospot|e4z|e4h' components \
       --include='*.cpp' --include='*.hpp' --include='CMakeLists.txt' |
     grep -vE '^[^:]+:[0-9]+:[[:space:]]*//'; then
    echo "product names in shared code"
    rc=1
  fi
  return $rc
}

demo_image() {
  idf.py -C test/demo_app -B "$PWD/build/demo-$1" \
    -DSDKCONFIG="$PWD/build/demo-$1.sdkconfig" -DIDF_TARGET="$1" build
}

step "layers" check_layers
web_tests() {
  local rc=0
  cd test/demo_app || return 1
  python3 -m unittest discover -s ../web || rc=1
  if command -v node >/dev/null 2>&1; then node --test ../web || rc=1; fi
  cd - >/dev/null || return 1
  return $rc
}

step "host tests" tools/host_tests.sh
step "web tests (demo firmware)" web_tests
if command -v idf.py >/dev/null 2>&1; then
  step "demo image (esp32c3)" demo_image esp32c3
else
  echo "--- demo image skipped: idf.py not found (source ESP-IDF's export.sh)"
fi

if [ $failed -ne 0 ]; then
  echo "CHECK FAILED"
  exit 1
fi
echo "CHECK OK"
