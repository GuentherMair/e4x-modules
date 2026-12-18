#!/usr/bin/env bash
# Builds and runs the host tests with plain g++ or clang++: no PlatformIO, no
# ESP-IDF. Address and undefined-behaviour sanitizers are on, as in the
# PlatformIO environment `native`.
#
#   tools/host_tests.sh                 all suites
#   tools/host_tests.sh test_net ...    some suites
#   PROJECT=/path/to/firmware tools/host_tests.sh
#                                       the suites of a firmware, built from
#                                       its components plus the ones here
set -u
MODULES=$(cd "$(dirname "$0")/.." && pwd)
PROJECT=$(cd "${PROJECT:-$MODULES}" && pwd)
OUT=${OUT:-$PROJECT/build/host}
CXX=${CXX:-g++}
CC=${CC:-cc}
JOBS=${JOBS:-$(getconf _NPROCESSORS_ONLN)}
UNITY=${UNITY_DIR:-$MODULES/build/unity/src}
mkdir -p "$OUT/obj"

if [ ! -f "$UNITY/unity.c" ]; then
  git clone -q --depth 1 -b v2.6.1 \
    https://github.com/ThrowTheSwitch/Unity "$MODULES/build/unity" || exit 1
fi

# A component of the project wins over one of the same name here. The demo
# product stands in only for this repository's own tests.
COMPONENTS=()
add() {
  local dir name have
  for dir in "$1"/*/; do
    [ -d "$dir" ] || continue
    name=$(basename "$dir")
    for have in ${COMPONENTS[@]+"${COMPONENTS[@]}"}; do
      [ "$(basename "$have")" = "$name" ] && continue 2
    done
    COMPONENTS+=("${dir%/}")
  done
}
add "$PROJECT/components"
if [ "$PROJECT" = "$MODULES" ]; then add "$MODULES/test/demo"
else add "$MODULES/components"; fi

FLAGS="-std=c++17 -Wall -Wextra -Werror -g -fno-omit-frame-pointer"
FLAGS="$FLAGS -fsanitize=address,undefined -fno-sanitize-recover=undefined"
FLAGS="$FLAGS -DUNITY_INCLUDE_DOUBLE -I$UNITY -I$PROJECT/test/fakes"
[ "$PROJECT" = "$MODULES" ] || FLAGS="$FLAGS -I$MODULES/test/fakes"
for c in "${COMPONENTS[@]}"; do
  [ -d "$c/include" ] && FLAGS="$FLAGS -I$c/include"
  [ -d "$c/core" ] && FLAGS="$FLAGS -I$c/core"
done

$CC -g -DUNITY_INCLUDE_DOUBLE -c "$UNITY/unity.c" -o "$OUT/unity.o" || exit 1
rm -f "$OUT"/obj/*.o "$OUT/libcore.a"
for c in "${COMPONENTS[@]}"; do
  for f in "$c"/core/*.cpp; do
    [ -f "$f" ] && echo "$f $OUT/obj/$(basename "$c")_$(basename "$f" .cpp).o"
  done
done | xargs -P "$JOBS" -L1 sh -c "$CXX $FLAGS -c \"\$0\" -o \"\$1\"" || exit 1
ar rcs "$OUT/libcore.a" "$OUT"/obj/*.o || exit 1

run_suite() {
  local s=$1 b=$OUT/$1
  # shellcheck disable=SC2086
  if ! $CXX $FLAGS -I"$PROJECT/test/$s" "$PROJECT/test/$s"/*.cpp \
       "$OUT/libcore.a" "$OUT/unity.o" -o "$b" 2>"$b.err"; then
    echo "BUILD FAILED  $s"; grep -m3 -E "error|undefined" "$b.err"; return 1
  fi
  if "$b" >"$b.out" 2>&1; then
    printf 'ok      %-28s %s\n' "$s" "$(grep -aE '^[0-9]+ Tests' "$b.out")"
  else
    echo "FAILED  $s"; grep -aE ':FAIL|ERROR:|runtime error' "$b.out" | head -5
    return 1
  fi
}
export -f run_suite
# A failed assertion jumps over destructors: without this, Linux reports the
# leak instead of the failure. macOS has no leak detection at all.
export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=0}
export CXX FLAGS PROJECT OUT

if [ $# -gt 0 ]; then suites=("$@")
else suites=(); for d in "$PROJECT"/test/test_*/; do
  suites+=("$(basename "$d")"); done; fi
printf '%s\n' "${suites[@]}" | xargs -P "$JOBS" -I{} bash -c 'run_suite {}'
rc=$?
for s in "${suites[@]}"; do cat "$OUT/$s.out" 2>/dev/null; done |
  grep -aE '^[0-9]+ Tests' |
  awk '{t+=$1; f+=$3; i+=$5} END {print t " tests, " f " failures, " i " ignored"}'
exit $((rc != 0))
