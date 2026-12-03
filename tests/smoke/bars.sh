#!/bin/bash
# Bars per output and hotplug (#21), inside headless Sway:
#   tools/bench/run.sh tests/smoke/bars.sh builddir/src/lunebar
# A bar's exclusive zone shows as its workspace's rect starting below y = 0.
set -euo pipefail
bar=$1

fail() { echo "FAIL: $*"; exit 1; }

# The y of the first workspace on an output, once it is above zero, within 5 s.
reserved() {
    local y
    for _ in $(seq 25); do
        y=$(swaymsg -t get_workspaces | jq -r --arg o "$1" '[.[] | select(.output == $o)][0].rect.y // 0')
        [ "$y" -gt 0 ] && { echo "$y"; return; }
        sleep 0.2
    done
    echo 0
}

outputs() { swaymsg -t get_outputs | jq -r '.[].name' | sort; }

# Creates a headless output and prints its name.
plug() {
    local before
    before=$(outputs)
    swaymsg -q create_output
    comm -13 <(echo "$before") <(outputs) | head -1
}

log=$(mktemp)
"$bar" 2>"$log" &
pid=$!
trap 'kill "$pid" 2>/dev/null || true; rm -f "$log"' EXIT

first=$(outputs | head -1)
height=$(reserved "$first")
[ "$height" -gt 0 ] || fail "no bar on $first"
echo "ok: bar on $first ($height px)"

# Exactly one bar's height: two bars on one output would reserve twice as much.
one_bar() {
    local y
    y=$(reserved "$1")
    [ "$y" -gt 0 ] || fail "no bar on $1 ($2)"
    [ "$y" -eq "$height" ] || fail "$1 reserves $y px, not $height: more than one bar ($2)"
}

second=$(plug)
[ -n "$second" ] || fail "create_output added no output"
one_bar "$second" hotplugged
one_bar "$first" "after hotplug"
echo "ok: bar on hotplugged $second"

swaymsg -q output "$second" unplug
sleep 0.5
kill -0 "$pid" 2>/dev/null || fail "bar exited when $second was unplugged"
echo "ok: bar survives unplugging $second"

# Every output gone at once must not end the process either.
swaymsg -q output "$first" unplug
sleep 0.5
kill -0 "$pid" 2>/dev/null || fail "bar exited with no outputs"
echo "ok: bar survives having no outputs"

third=$(plug)
one_bar "$third" replugged
echo "ok: bar on $third after replug"

# GLib's format ("Gtk-CRITICAL **"), not Mesa's own lines about the software renderer.
if grep -E -- '-(CRITICAL|WARNING) \*\*' "$log"; then fail "the bar logged warnings"; fi
echo "ok: nothing logged"
