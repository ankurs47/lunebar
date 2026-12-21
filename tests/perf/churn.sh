#!/bin/bash
# Leak check under hotplug and config reloads, inside headless Sway:
#   tools/bench/run.sh tests/perf/churn.sh target/release/lunebar [cycles]
# Plugs and unplugs an output repeatedly, then reloads the config repeatedly, and fails if the bar's
# memory keeps growing. A warm-up lets GTK fill its caches first; after it, each cycle should give
# back what it took.
# shellcheck source=../smoke/lib.sh
source "$(dirname "$0")/../smoke/lib.sh"
lunebar=$(resolve_bin "${1:-}")
cycles=${2:-60}
warmup=10
# KiB the bar may grow over the measured cycles: allocator slack, not per-cycle growth.
allowed=2048

config=$(mktemp -d)
trap 'stop; rm -rf "$log" "$config"' EXIT
mkdir -p "$config/lunebar"
init=$config/lunebar/init.js
echo "export default { bars: { main: { height: 30, center: ['x'] } } };" >"$init"
XDG_CONFIG_HOME=$config start "$lunebar"
first=$(outputs | head -1)
scenario="startup"
expect "$first" 30 30

# Runs `$1` (a function) warm-up and then measured cycles; fails if PSS grew past the allowance.
churn() {
    for _ in $(seq "$warmup"); do "$1"; done
    sleep 1
    local before after growth
    before=$(pss)
    for _ in $(seq "$cycles"); do "$1"; done
    sleep 1
    after=$(pss)
    growth=$((after - before))
    echo "PSS after warm-up ${before} KiB, after $cycles cycles ${after} KiB: grew ${growth} KiB" \
        "($((growth / cycles)) KiB a cycle)"
    [ "$growth" -le "$allowed" ] || fail "grew ${growth} KiB over $cycles cycles, allowed ${allowed} ($scenario)"
}

hotplug() {
    local out
    out=$(plug)
    expect "$out" 30 30
    unplug "$out"
}

# Each reload alternates the height, so the bar shows it was replaced.
height=30
reload() {
    height=$((height == 30 ? 32 : 30))
    echo "export default { bars: { main: { height: $height, center: ['x'] } } };" >"$init"
    expect "$first" "$height" "$height"
}

scenario="hotplug churn: $cycles cycles"
churn hotplug
expect "$first" 30 30
ok

scenario="reload churn: $cycles cycles"
churn reload
ok
