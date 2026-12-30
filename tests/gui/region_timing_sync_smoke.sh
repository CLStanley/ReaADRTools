#!/bin/sh
# Linux REAPER smoke: region timing synchronization.
#
# Seeds a canonical ADR session model, creates project regions whose canonical
# names match seeded cues (one shifted, one exact), triggers the native
# Update Cues From Regions action, and asserts the canonical model adopted
# the shifted region timing while the exact cue stayed unchanged. The Cue
# Manager is opened on top of the synced session for the visual audit.
#
# Run from the repository root through the namespace-isolated display helper:
#   python3 tests/run_linux_gui.py :87 sh tests/gui/region_timing_sync_smoke.sh
#
# The run is fully isolated: a dedicated fixture profile under /tmp, the
# repository's built extension installed with checksum verification, an
# xdotool dialog approver for the native summaries, and screenshots plus
# result logs collected under build/gui-smoke/ (gitignored).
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

reaper -new -nosplash "$script_dir/region_timing_sync_smoke.lua" \
  >"$FIXTURE/reaper-stdout.log" 2>"$FIXTURE/reaper-stderr.log" &
REAPER_PID=$!

# The driver waits for extension load, seeds the model, blocks on the native
# summary (approved by the sidecar), asserts the canonical model, and opens
# the Manager before writing the result file.
waited=0
while [ ! -f "$SMOKE_RESULT_FILE" ] && [ "$waited" -lt 180 ]; do
  sleep 0.5
  waited=$((waited + 1))
done

if [ ! -f "$SMOKE_RESULT_FILE" ]; then
  # Diagnostic dump: what windows existed when the driver stalled?
  echo '--- windows at timeout:' > "$FIXTURE/timeout-windows.log"
  for wid in $("$XDOT" search --name '.' 2>/dev/null || true); do
    echo "  $wid: $("$XDOT" getwindowname "$wid" 2>/dev/null || true)" >> "$FIXTURE/timeout-windows.log"
  done
fi

# Give the Manager a moment to paint before the visual audit capture.
sleep 2
fixture_screenshot "region-timing-sync.png" "$repo_root"

fixture_stop_reaper "$REAPER_PID"
touch "$FIXTURE/done"
fixture_stop_approver

cp "$FIXTURE/reaper-stderr.log" "$repo_root/build/gui-smoke/region-timing-sync-reaper-stderr.log" 2>/dev/null || true
cp "$FIXTURE/reaper-stdout.log" "$repo_root/build/gui-smoke/region-timing-sync-reaper-stdout.log" 2>/dev/null || true
cp "$XDG_CONFIG_HOME/REAPER/UserPlugins/reaper_reaadr.log" "$repo_root/build/gui-smoke/region-timing-sync-extension.log" 2>/dev/null || true
cp "$FIXTURE/project.rpp" "$repo_root/build/gui-smoke/region-timing-sync-project.rpp" 2>/dev/null || true
cp "$XDG_CONFIG_HOME/REAPER/reaadr_cue.wav" "$repo_root/build/gui-smoke/region-timing-sync-resource-cue.wav" 2>/dev/null || true
cp "$FIXTURE/reaadr_cue.wav" "$repo_root/build/gui-smoke/region-timing-sync-fixture-cue.wav" 2>/dev/null || true
cp "$FIXTURE/Media/reaadr_cue.wav" "$repo_root/build/gui-smoke/region-timing-sync-media-cue.wav" 2>/dev/null || true
cp "$FIXTURE/driver-debug.log" "$repo_root/build/gui-smoke/region-timing-sync-driver-debug.log" 2>/dev/null || true
cp "$FIXTURE/approver.log" "$repo_root/build/gui-smoke/region-timing-sync-approver.log" 2>/dev/null || true
cp "$FIXTURE/timeout-windows.log" "$repo_root/build/gui-smoke/region-timing-sync-timeout-windows.log" 2>/dev/null || true
if [ -n "${FIXTURE_EXTENSION_SHA:-}" ]; then
  echo "extension sha256: $FIXTURE_EXTENSION_SHA"
fi

fixture_report "$SMOKE_RESULT_FILE" "$repo_root" "region-timing-sync"
