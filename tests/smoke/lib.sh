#!/bin/bash
# Helpers for scripts that drive a bar inside headless Sway (tools/bench/run.sh). Source it, set
# `scenario` before each check, and use `start` to run the bar under test; its stderr is in $log.
set -euo pipefail

# A private session bus with no notification daemon: a broken config's notification mustn't reach
# the desktop running the tests, and its sending logs a warning scenarios can wait for.
if [ -z "${LUNEBAR_SMOKE_BUS:-}" ]; then
    LUNEBAR_SMOKE_BUS=1 exec dbus-run-session --config-file="$(dirname "${BASH_SOURCE[0]}")/session-bus.conf" \
        -- "$0" "$@"
fi

log=$(mktemp)
pid=
scenario=

fail() {
    echo "FAIL: $*"
    echo "--- bar log"
    cat "$log"
    exit 1
}

stop() {
    [ -n "$pid" ] || return 0
    kill "$pid" 2>/dev/null || true
    wait "$pid" 2>/dev/null || true
    pid=
}
trap 'stop; rm -f "$log"' EXIT

start() {
    stop
    "$@" 2>"$log" &
    pid=$!
}

outputs() { swaymsg -t get_outputs | jq -r '.[].name' | sort; }

# Creates a headless output and prints its name.
plug() {
    local before
    before=$(outputs)
    swaymsg -q create_output
    comm -13 <(echo "$before") <(outputs) | head -1
}

unplug() { swaymsg -q output "$1" unplug; }

# "y reserved" for an output: its workspace's top, and how much of its height bars take. A bar's
# exclusive zone shows there: the workspace starts below a top bar and is shorter by every zone.
area() {
    local out=$1
    local h
    h=$(swaymsg -t get_outputs | jq -r --arg o "$out" '.[] | select(.name == $o) | .rect.height')
    swaymsg -t get_workspaces | jq -r --arg o "$out" --argjson h "$h" \
        '[.[] | select(.output == $o and .visible)][0] | "\(.rect.y) \($h - .rect.height)"'
}

# Runs a command every 50 ms until it succeeds, for up to 10 s. Fine-grained, as most waits are
# for a bar that answers in a few milliseconds.
eventually() {
    for _ in $(seq 200); do
        "$@" && return 0
        sleep 0.05
    done
    return 1
}

# Waits up to 10 s for an output's area to be "y reserved".
expect() {
    local out=$1 want="$2 $3" got
    for _ in $(seq 200); do
        got=$(area "$out")
        [ "$got" = "$want" ] && return 0
        sleep 0.05
    done
    alive
    fail "$out: workspace y and reserved height are '$got', expected '$want' ($scenario)"
}

# Waits up to 10 s for the bar to log a line matching the pattern.
logged() {
    eventually grep -q "$1" "$log" && return 0
    alive
    fail "never logged '$1' ($scenario)"
}

gone() { ! kill -0 "$pid" 2>/dev/null; }

alive() {
    kill -0 "$pid" 2>/dev/null && return 0
    local status=0
    wait "$pid" || status=$?
    pid=
    fail "the bar exited with status $status ($scenario)"
}

# Fails on a warning or error from Lunebar's core or a library (GTK, GLib): lines are
# `10:42:07.381 W source ...`. The config's own errors are what some scenarios test for.
quiet() {
    if grep -E '^[0-9:.]+ [WE] ' "$log" | grep -Ev '^[0-9:.]+ [WE] config '; then
        fail "the bar logged warnings ($scenario)"
    fi
}

ok() {
    alive
    quiet
    echo "ok: $scenario"
}

# Proportional set size of the bar under test, in KiB.
pss() { awk '/^Pss:/ { print $2 }' "/proc/$pid/smaps_rollup"; }

# Resolves the binary path from $1 (an executable path, or a build directory holding `lunebar`).
resolve_bin() {
    local target=${1:-}
    [ -n "$target" ] || {
        echo "usage: $0 <lunebar-binary> ..." >&2
        exit 2
    }
    [ -d "$target" ] && target="$target/lunebar"
    [ -x "$target" ] || {
        echo "not executable: $target" >&2
        exit 2
    }
    realpath "$target"
}
