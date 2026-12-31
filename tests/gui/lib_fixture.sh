#!/bin/sh
# Shared helpers for the isolated Linux REAPER smoke tests.
#
# These functions are sourced by tests/gui/*_smoke.sh entry points, which are
# designed to run under the namespace-isolated display helper:
#   python3 tests/run_linux_gui.py :87 sh tests/gui/<smoke>.sh
#
# Every smoke run gets a dedicated, non-hidden fixture directory under /tmp
# with its own REAPER profile (XDG_CONFIG_HOME). The helper already isolates
# /tmp, the network, and the PID namespace; these helpers add the REAPER
# profile, the extension install, and dialog/input tooling on top.

# Creates a fresh fixture directory and isolated REAPER profile. Sets FIXTURE.
fixture_setup() {
  FIXTURE=$(mktemp -d /tmp/reaadr-smoke-XXXXXX)
  export XDG_CONFIG_HOME="$FIXTURE/config"
  mkdir -p "$XDG_CONFIG_HOME/REAPER/UserPlugins"
}

# Installs the repository extension build into the fixture profile and fails
# closed when the installed binary does not match the built artifact.
fixture_install_extension() {
  repo_root=$1
  built="$repo_root/build/extension/reaper_reaadr-x86_64.so"
  if [ ! -f "$built" ]; then
    echo "missing extension build: $built (run make -C extension all first)" >&2
    return 1
  fi
  cp "$built" "$XDG_CONFIG_HOME/REAPER/UserPlugins/reaper_reaadr-x86_64.so"
  built_sum=$(sha256sum "$built" | cut -d' ' -f1)
  installed_sum=$(sha256sum "$XDG_CONFIG_HOME/REAPER/UserPlugins/reaper_reaadr-x86_64.so" | cut -d' ' -f1)
  if [ "$built_sum" != "$installed_sum" ]; then
    echo "extension binary mismatch between build and fixture install" >&2
    return 1
  fi
  FIXTURE_EXTENSION_SHA="$built_sum"
}

# Resolves xdotool from PATH or the Nix store. Exports XDOT.
fixture_resolve_xdotool() {
  # command -v exits nonzero when absent; keep set -e from aborting the
  # fallback lookup.
  XDOT=$(command -v xdotool 2>/dev/null || true)
  if [ -z "$XDOT" ]; then
    XDOT=$(ls -d /nix/store/*xdotool-*/bin/xdotool 2>/dev/null | head -1 || true)
  fi
  if [ -z "$XDOT" ] || [ ! -x "$XDOT" ]; then
    echo "xdotool is required for dialog approval (PATH or nix store)" >&2
    return 1
  fi
  export XDOT
}

# Captures a full-screen screenshot for the visual audit trail. Artifacts live
# in the repository build directory so they survive the namespace's private
# /tmp; build/ is gitignored.
fixture_screenshot() {
  name=$1
  repo_root=$2
  mkdir -p "$repo_root/build/gui-smoke"
  import -window root "$repo_root/build/gui-smoke/$name" 2>/dev/null || true
}

# Starts the background dialog approver. It grants focus to known REAPER
# dialogs and presses Return, which activates the default button of the
# extension confirmations (Yes/OK). The approver stops when DONE_FILE exists
# or when stopped explicitly with fixture_stop_approver.
fixture_start_approver() {
  done_file=$1
  approver_log=$2
  (
    while [ ! -f "$done_file" ]; do
      {
        echo "--- $(date +%H:%M:%S)"
        for wid in $("$XDOT" search --name '.' 2>/dev/null || true); do
          echo "  $wid: $("$XDOT" getwindowname "$wid" 2>/dev/null || true)"
        done
      } >> "$approver_log" 2>/dev/null || true
      for title in "ReaADR Generate Cues" "ReaADR Region Timing" \
                   "ReaADR Session Model" "ReaADR Cue Cleanup" \
                   "ReaADR: Character Filter" \
                   "Error opening devices" \
                   "REAPER v[0-9.]* - EVALUATION LICENSE" "About REAPER"; do
        for wid in $("$XDOT" search --name "$title" 2>/dev/null || true); do
          # Never let a failed focus/key send abort the approver loop.
          { "$XDOT" windowfocus "$wid" 2>/dev/null &&
            "$XDOT" key --clearmodifiers Return 2>/dev/null; } || true
        done
      done
      sleep 0.5
    done
  ) &
  APPROVER_PID=$!
}

fixture_stop_approver() {
  if [ -n "${APPROVER_PID:-}" ]; then
    kill "$APPROVER_PID" 2>/dev/null || true
    wait "$APPROVER_PID" 2>/dev/null || true
    APPROVER_PID=
  fi
}

# Requests a clean shutdown of the fixture-owned REAPER process. A second
# REAPER instance is deliberately avoided: relaunching REAPER just to send the
# close command proved slow under the smoke namespace. SIGTERM is sufficient
# for the disposable fixture project; the harness reaps anything left over.
fixture_stop_reaper() {
  reaper_pid=$1
  if [ -z "$reaper_pid" ]; then return 0; fi
  kill "$reaper_pid" 2>/dev/null || true
  i=0
  while kill -0 "$reaper_pid" 2>/dev/null && [ "$i" -lt 10 ]; do
    sleep 0.5
    i=$((i + 1))
  done
  if kill -0 "$reaper_pid" 2>/dev/null; then
    kill -9 "$reaper_pid" 2>/dev/null || true
  fi
  wait "$reaper_pid" 2>/dev/null || true
}

# Prints the smoke result and returns the process exit code. The driver
# writes one "PASS/FAIL - <check>" line per check plus a final RESULT line.
fixture_report() {
  result_file=$1
  repo_root=$2
  name=$3
  if [ -f "$result_file" ]; then
    cat "$result_file"
    cp "$result_file" "$repo_root/build/gui-smoke/$name-result.txt" 2>/dev/null || true
    if grep -q "^RESULT pass" "$result_file"; then
      return 0
    fi
    return 1
  fi
  echo "FAIL - smoke driver produced no result (timeout or startup failure)"
  return 1
}
