#!/bin/sh
# Command availability smoke test.
#
# Validates that all native workflow commands are available and can be
# invoked. This provides baseline coverage for workflows that require
# interactive dialogs (which are difficult to automate in headless runs).
#
# Usage: python3 tests/run_linux_gui.py :87 sh tests/gui/command_availability_smoke.sh

set -eu

script_dir=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
repo_root=$(CDPATH='' cd -- "$script_dir/../.." && pwd)
. "$script_dir/lib_fixture.sh"

fixture_setup
fixture_install_extension "$repo_root"
fixture_resolve_xdotool

export SMOKE_RESULT_FILE="$FIXTURE/result.txt"
export SMOKE_PROJECT="$FIXTURE/project.rpp"
export SMOKE_DEBUG_FILE="$FIXTURE/driver-debug.log"

fixture_start_approver "$FIXTURE/done" "$FIXTURE/approver.log"
trap 'fixture_stop_approver; fixture_stop_reaper "${REAPER_PID:-}"' EXIT INT TERM

reaper -new -nosplash "$script_dir/command_availability_smoke.lua" \
  >"$FIXTURE/reaper-stdout.log" 2>"$FIXTURE/reaper-stderr.log" &

REAPER_PID=$!

# Poll for the result file (written by the driver when complete). Timeout
# after 180 seconds; dump window list on timeout for diagnosis.
timeout=180
while [ ! -f "$SMOKE_RESULT_FILE" ] && [ "$timeout" -gt 0 ]; do
  sleep 2
  timeout=$((timeout - 2))
done

if [ ! -f "$SMOKE_RESULT_FILE" ]; then
  echo "FAIL - smoke driver timeout (${SMOKE_RESULT_FILE} not found)" >&2
  {
    echo "--- $(date +%H:%M:%S)"
    for wid in $("$XDOT" search --name '.' 2>/dev/null || true); do
      echo "  $wid: $("$XDOT" getwindowname "$wid" 2>/dev/null || true)"
    done
  } > "$FIXTURE/timeout-windows.log" 2>/dev/null || true
fi

fixture_stop_reaper "$REAPER_PID"
touch "$FIXTURE/done"
fixture_stop_approver
fixture_screenshot "command-availability.png" "$repo_root"

# Copy diagnostics to the repository build directory (gitignored).
mkdir -p "$repo_root/build/gui-smoke"
cp "$FIXTURE/reaper-stderr.log" "$repo_root/build/gui-smoke/command-availability-reaper-stderr.log" 2>/dev/null || true
cp "$FIXTURE/reaper-stdout.log" "$repo_root/build/gui-smoke/command-availability-reaper-stdout.log" 2>/dev/null || true
cp "$XDG_CONFIG_HOME/REAPER/UserPlugins/reaper_reaadr.log" "$repo_root/build/gui-smoke/command-availability-extension.log" 2>/dev/null || true
cp "$FIXTURE/project.rpp" "$repo_root/build/gui-smoke/command-availability-project.rpp" 2>/dev/null || true
cp "$FIXTURE/driver-debug.log" "$repo_root/build/gui-smoke/command-availability-driver-debug.log" 2>/dev/null || true
cp "$FIXTURE/approver.log" "$repo_root/build/gui-smoke/command-availability-approver.log" 2>/dev/null || true
cp "$FIXTURE/timeout-windows.log" "$repo_root/build/gui-smoke/command-availability-timeout-windows.log" 2>/dev/null || true

fixture_report "$SMOKE_RESULT_FILE" "$repo_root" "command-availability"