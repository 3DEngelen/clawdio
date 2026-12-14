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
status_payload_test_deps() {
  if [ ! -f "$ARDUINOJSON_DIR/ArduinoJson.h" ]; then
    mkdir -p "$ARDUINOJSON_DIR"
    curl -fsSL -o "$ARDUINOJSON_DIR/ArduinoJson.h" \
      "https://github.com/bblanchon/ArduinoJson/releases/download/v$ARDUINOJSON_VERSION/ArduinoJson-v$ARDUINOJSON_VERSION.h"
  fi
}
status_payload_test() {
  status_payload_test_deps || return 1
  "$CXX" -std=c++17 -Wall -I src/api -I "$ARDUINOJSON_DIR" \
    tests/status_payload_test.cpp src/api/status_payload.cpp -o "$OUT/status_payload_test" &&
    "$OUT/status_payload_test" tests/fixtures/status
}

# The USB serial receiver (raw bytes -> Status payloads) against the same fixtures.
serial_status_test() {
  status_payload_test_deps || return 1
  "$CXX" -std=c++17 -Wall -Wextra -I src/api -I "$ARDUINOJSON_DIR" \
    tests/serial_status_test.cpp src/api/serial_status.cpp src/api/status_payload.cpp -o "$OUT/serial_status_test" &&
    "$OUT/serial_status_test" tests/fixtures/status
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

# The hero layout draws the Header strip from the view model's snapshot: it must not
# reach for Accounts (the lock is taken once, in the compositor's _sync_header).
hero_layout_takes_no_lock() {
  if grep -n 'Accounts::\|accounts\.h' src/display/hero_layout.cpp src/display/hero_layout.h; then
    echo "hero layout must not use Accounts; read view->header"
    return 1
  fi
}

# The compositor knows no Board: no preprocessor branch on a Board flag (HAS_*) in
# display_engine.cpp; what differs per Board lives behind the layout interface
# (hero_layout.h / round_layout.h, picked by BOARD_LAYOUT in the board_layout.h).
compositor_has_no_board_branches() {
    if grep -n '^[[:space:]]*#[[:space:]]*\(if\|ifdef\|ifndef\|elif\).*\(HAS_\|BOARD_\|CLAWDIO_\)' src/display/display_engine.cpp; then
        echo "display_engine.cpp must not branch on the Board; move it into the layout"
        return 1
    fi
}

# One owner for the screen's inputs (#82): no global app data, and the display side reads the
# state machine only through its published snapshot (display_task.cpp) and takes no lock.
snapshot_is_the_only_seam() {
  local rc=0
  if grep -rn 'g_app_data\|app_data_t' src; then echo "the global app data is gone: use events and the snapshot"; rc=1; fi
  if grep -n 'Accounts::\|accounts\.h\|state_machine\.h\|StateMachine::' src/display/display_engine.cpp src/display/display_engine.h src/display/hero_layout.cpp src/display/round_layout.cpp; then
    echo "the display engine and layouts read the snapshot only"; rc=1; fi
  # Other tasks never call the engine's setters: only the display task applies a snapshot.
  if grep -rn 'DisplayEngine::\(update_notification\|update_tokens\|update_gauge\|update_wifi_icon\|set_focus_mode\|set_gauge_mode\|set_usage_visible\|set_brightness\)' src; then
    echo "post an event instead of calling the display engine"; rc=1; fi
  return $rc
}

# Baseline renders of the display engine per Board: the real engine draws into an
# in-memory Panel (tests/host/) and each scenario is compared with its golden file in
# tests/golden/display/<board>/. After a change to how a layout looks ON PURPOSE:
#   UPDATE_GOLDEN=1 bash tests/run_host_tests.sh
# then review the changed goldens (add --ppm <dir> to the test binary to view a render).
display_baseline_test() {
  local board="$1" extra=() langs=(src/i18n/lang_pt.cpp) rc=0
  if [ "$board" = core2 ]; then
    extra=(-I assets/generated/core2 -DCLAWDIO_LANG_NL); langs+=(src/i18n/lang_nl.cpp)
  else
    extra=(-I assets/generated)
  fi
  # -ffp-contract=off keeps the float maths identical on every compiler; the
  # prelude swaps atan2f for a libm-independent one (see tests/host/shim/host_prelude.h).
  "$CXX" -std=c++17 -Wall -ffp-contract=off -include tests/host/shim/host_prelude.h \
    -I tests/host/shim -I tests/host -I "src/boards/$board" "${extra[@]}" -I src/display -DCLAWDIO_LANG_PT \
    tests/display_baseline_test.cpp tests/host/mem_panel.cpp tests/host/host_stubs.cpp \
    src/display/display_engine.cpp src/display/hero_layout.cpp src/display/round_layout.cpp src/display/gauge_renderer.cpp src/display/text_renderer.cpp \
    src/display/icons.cpp src/i18n/i18n.cpp src/i18n/lang_en.cpp "${langs[@]}" \
    -o "$OUT/display_baseline_$board" || return 1
  local flag=(); [ -n "${UPDATE_GOLDEN:-}" ] && flag=(--update)
  mkdir -p "tests/golden/display/$board"
  # tr: a Windows build prints CRLF.
  for sc in $("$OUT/display_baseline_$board" --list | tr -d '\r'); do
    "$OUT/display_baseline_$board" "$sc" --golden "tests/golden/display/$board" "${flag[@]}" || rc=1
  done
  # Dirty layers through the compositor, and the set of layers the layout paints.
  "$OUT/display_baseline_$board" --dirty || rc=1
  return $rc
}

# The pure transition rules, built with NO Arduino shim on the include path: an Arduino
# or FreeRTOS include in state_transition.* fails here. Pure tests first, then the shell
# (state_machine.cpp) driven through its public interface against recording engine stubs.
state_transition_test() {
  "$CXX" -std=c++17 -Wall -Wextra -I src/state -I src/boards/core2 -I assets/generated/core2 \
    tests/state_transition_test.cpp src/state/state_transition.cpp -o "$OUT/state_transition_test" &&
    "$OUT/state_transition_test"
}
# The Notification line owner alone: pure, no Arduino shim.
notification_line_test() {
  "$CXX" -std=c++17 -Wall -Wextra -I src/state tests/notification_line_test.cpp src/state/notification_line.cpp -o "$OUT/notification_line_test" &&
    "$OUT/notification_line_test"
}
# The logic task's tick schedule alone (pure).
logic_cadence_test() {
  "$CXX" -std=c++17 -Wall -Wextra -I src/state tests/logic_cadence_test.cpp -o "$OUT/logic_cadence_test" &&
    "$OUT/logic_cadence_test"
}
# The inbox alone: plain counting lock, no Arduino shim, no FreeRTOS (the lock seam).
inbox_test() {
  "$CXX" -std=c++17 -Wall -Wextra -I src/state tests/inbox_test.cpp src/state/inbox.cpp -o "$OUT/inbox_test" &&
    "$OUT/inbox_test"
}
# The shell links the real Accounts (freertos shim in tests/host/shim/freertos) and the real
# inbox; only the engines and the inbox's lock are stand-ins (tests/host/state_stubs.cpp).
state_machine_test() {
  "$CXX" -std=c++17 -Wall -I tests/host/shim -I tests/host -I src/boards/core2 -I assets/generated/core2 -I src/state -I src/display \
    -DCLAWDIO_LANG_PT tests/state_machine_test.cpp tests/host/state_stubs.cpp \
    src/state/state_machine.cpp src/state/state_transition.cpp src/state/app_state.cpp \
    src/state/accounts.cpp src/state/inbox.cpp src/state/notification_line.cpp -o "$OUT/state_machine_test" &&
    "$OUT/state_machine_test"
}

# Arduino-ESP32 core 2.x builds firmware with -std=gnu++11 (the host tests use C++17).
# Compile every display file the firmware builds, per Board, with the firmware's dialect
# and warnings so C++14/17 never sneaks in. The include paths are the ones in
# platformio.ini: the C3 gets assets/generated only (no core2 dir), so a hero-layout-only
# include that escaped its HAS_HERO_LAYOUT guard fails here for the C3.
firmware_dialect_compile() {
  local board rc=0 extra f h tu
  for board in c3 core2; do
    if [ "$board" = core2 ]; then extra=(-I assets/generated/core2); else extra=(-I assets/generated); fi
    local flags=(-std=gnu++11 -Wall -Wextra -c -include tests/host/shim/host_prelude.h
      -I tests/host/shim -I "src/boards/$board" "${extra[@]}" -I src/display -DCLAWDIO_LANG_PT)
    for f in display_engine hero_layout round_layout gauge_renderer; do
      "$CXX" "${flags[@]}" "src/display/$f.cpp" -o "$OUT/dialect_${board}_$f.o" || { echo "gnu++11 failed: $board $f.cpp"; rc=1; }
    done
    for h in view_model layout_frame text_wrap usage_view header_strip layout_interface; do
      [ -f "src/display/$h.h" ] || continue
      tu="$OUT/dialect_${board}_$h.cpp"
      printf '#include "%s.h"\n' "$h" > "$tu"
      "$CXX" "${flags[@]}" "$tu" -o "$tu.o" || { echo "gnu++11 failed: $board $h.h"; rc=1; }
    done
    # The state machine: the pure rules (no shim needed, but harmless) and the shell.
    for f in state_transition state_machine app_state; do
      "$CXX" "${flags[@]}" -I src/state "src/state/$f.cpp" -o "$OUT/dialect_${board}_$f.o" || { echo "gnu++11 failed: $board $f.cpp"; rc=1; }
    done
    tu="$OUT/dialect_${board}_state_transition.cpp"
    printf '#include "state_transition.h"\n' > "$tu"
    "$CXX" "${flags[@]}" -I src/state "$tu" -o "$tu.o" || { echo "gnu++11 failed: $board state_transition.h"; rc=1; }
    # The inbox (the firmware lock glue, inbox_lock_freertos.cpp, needs the real FreeRTOS: CI only).
    "$CXX" "${flags[@]}" -I src/state src/state/inbox.cpp -o "$OUT/dialect_${board}_inbox.o" || { echo "gnu++11 failed: $board inbox.cpp"; rc=1; }
    # The Notification line owner, Accounts (slots only since #82), the language state and the touch
    # glue (posts wake/swipe events, reads the engine's account count). The task and network glue
    # (logic/display/api/wifi tasks, api_client, wifi_manager, messenger) needs the real Arduino and
    # FreeRTOS headers: CI only.
    for f in notification_line accounts; do
      "$CXX" "${flags[@]}" -I src/state "src/state/$f.cpp" -o "$OUT/dialect_${board}_$f.o" || { echo "gnu++11 failed: $board $f.cpp"; rc=1; }
    done
    "$CXX" "${flags[@]}" src/i18n/i18n.cpp -o "$OUT/dialect_${board}_i18n.o" || { echo "gnu++11 failed: $board i18n.cpp"; rc=1; }
    "$CXX" "${flags[@]}" -I src/state -I src/input src/input/touch_input.cpp -o "$OUT/dialect_${board}_touch_input.o" || { echo "gnu++11 failed: $board touch_input.cpp"; rc=1; }
    # Headers the API client now includes for the policy it no longer owns (#80).
    for h in state_machine accounts inbox inbox_lock notification_line; do
      tu="$OUT/dialect_${board}_$h.cpp"
      printf '#include "%s.h"\n' "$h" > "$tu"
      "$CXX" "${flags[@]}" -I src/state "$tu" -o "$tu.o" || { echo "gnu++11 failed: $board $h.h"; rc=1; }
    done
    # The USB serial receiver is pure; the serial task glue (Serial, FreeRTOS) is CI only.
    # ArduinoJson is not needed to compile it, only the parser's header.
    "$CXX" "${flags[@]}" -I src/api src/api/serial_status.cpp -o "$OUT/dialect_${board}_serial_status.o" || { echo "gnu++11 failed: $board serial_status.cpp"; rc=1; }
    # The USB transport (#89): the pure freshness rule and the transport setting's meaning (headers
    # only); the NVS glue (transport_pref.cpp) and the portal need the real Arduino headers: CI only.
    for h in link_freshness; do
      tu="$OUT/dialect_${board}_$h.cpp"
      printf '#include "%s.h"\n' "$h" > "$tu"
      "$CXX" "${flags[@]}" -I src/state "$tu" -o "$tu.o" || { echo "gnu++11 failed: $board $h.h"; rc=1; }
    done
    tu="$OUT/dialect_${board}_transport.cpp"
    printf '#include "transport.h"\n' > "$tu"
    "$CXX" "${flags[@]}" -I src/config "$tu" -o "$tu.o" || { echo "gnu++11 failed: $board transport.h"; rc=1; }
    # board_layout.h is reached through config.h; include it directly as well.
    tu="$OUT/dialect_${board}_board_layout.cpp"
    printf '#include "board_layout.h"\n' > "$tu"
    "$CXX" "${flags[@]}" "$tu" -o "$tu.o" || { echo "gnu++11 failed: $board board_layout.h"; rc=1; }
  done
  return $rc
}

step pio_envs_test "$PYTHON" tests/pio_envs_test.py
step touch_gesture_test host_test touch_gesture_test src/input
step header_strip_test host_test header_strip_test src/display
step usage_view_test host_test usage_view_test src/display
step health_view_test host_test health_view_test src/display
step text_wrap_test host_test text_wrap_test src/display
step hero_layout_takes_no_lock hero_layout_takes_no_lock
step compositor_has_no_board_branches compositor_has_no_board_branches
step snapshot_is_the_only_seam snapshot_is_the_only_seam
step html_escape_test host_test html_escape_test src/utils
step i18n_core_test host_test i18n_core_test src/i18n
step status_payload_test status_payload_test
step serial_status_test serial_status_test
step link_freshness_test host_test link_freshness_test src/state
step transport_test host_test transport_test src/config
step state_transition_test state_transition_test
step notification_line_test notification_line_test
step inbox_test inbox_test
step logic_cadence_test logic_cadence_test
step state_machine_test state_machine_test
step firmware_dialect_compile firmware_dialect_compile
step display_baseline_c3 display_baseline_test c3
step display_baseline_core2 display_baseline_test core2
step default_thresholds_test default_thresholds_test
step ascii_only_language_files ascii_only_language_files

if [ "${#failed[@]}" -gt 0 ]; then
  echo
  echo "FAILED: ${failed[*]}"
  exit 1
fi
echo
echo "All host tests passed."
