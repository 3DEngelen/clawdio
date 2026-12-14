#!/usr/bin/env bash
# Build and run every firmware host test. CI and local runs both call this.
# Run from anywhere: bash tests/run_host_tests.sh   (needs g++, python3, curl)
# Override the tools with CXX=clang++ or PYTHON=python.
set -euo pipefail

cd "$(dirname "$0")/.."
CXX="${CXX:-g++}"
PYTHON="${PYTHON:-python3}"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT

# ArduinoJson single header, same major as platformio.ini; fetched, never committed.
ARDUINOJSON_VERSION=7.4.3
ARDUINOJSON_DIR="${ARDUINOJSON_DIR:-${RUNNER_TEMP:-${TMPDIR:-/tmp}}/arduinojson-$ARDUINOJSON_VERSION}"

failed=()

# step <name> <function-or-command...>: run it, remember a failure, keep going.
step() {
  local name="$1"; shift
  echo "== $name"
  if ! ( "$@" ); then failed+=("$name"); fi
}

# host_test <name> <include dir>: build tests/<name>.cpp with -Wall and run it.
host_test() {
  "$CXX" -std=c++17 -Wall -I "$2" "tests/$1.cpp" -o "$OUT/$1" && "$OUT/$1"
}

# Status payload parser against the golden fixtures.
status_payload_test() {
  if [ ! -f "$ARDUINOJSON_DIR/ArduinoJson.h" ]; then
    mkdir -p "$ARDUINOJSON_DIR"
    curl -fsSL -o "$ARDUINOJSON_DIR/ArduinoJson.h" \
      "https://github.com/bblanchon/ArduinoJson/releases/download/v$ARDUINOJSON_VERSION/ArduinoJson-v$ARDUINOJSON_VERSION.h"
  fi
  "$CXX" -std=c++17 -Wall -I src/api -I "$ARDUINOJSON_DIR" \
    tests/status_payload_test.cpp src/api/status_payload.cpp -o "$OUT/status_payload_test" &&
    "$OUT/status_payload_test" tests/fixtures/status
}

# Firmware default Thresholds against the fixture the Daemon test shares.
default_thresholds_test() {
  "$CXX" -std=c++17 -Wall -I src/config -I src/boards/core2 \
    tests/default_thresholds_test.cpp -o "$OUT/default_thresholds_test" &&
    "$OUT/default_thresholds_test" tests/fixtures/settings/default_thresholds.json
}

# The on-device font has no accents.
ascii_only_language_files() {
  if LC_ALL=C grep -n $'[^\t -~]' src/i18n/*; then
    echo "Non-ASCII text in src/i18n"
    return 1
  fi
}

step pio_envs_test "$PYTHON" tests/pio_envs_test.py
step touch_gesture_test host_test touch_gesture_test src/input
step header_strip_test host_test header_strip_test src/display
step usage_view_test host_test usage_view_test src/display
step health_view_test host_test health_view_test src/display
step html_escape_test host_test html_escape_test src/utils
step i18n_core_test host_test i18n_core_test src/i18n
step status_payload_test status_payload_test
step default_thresholds_test default_thresholds_test
step ascii_only_language_files ascii_only_language_files

if [ "${#failed[@]}" -gt 0 ]; then
  echo
  echo "FAILED: ${failed[*]}"
  exit 1
fi
echo
echo "All host tests passed."
