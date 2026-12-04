#!/bin/bash
# Leak check under hotplug, inside headless Sway:
#   tools/bench/run.sh tests/perf/churn.sh builddir [cycles]
# Plugs and unplugs an output repeatedly and fails if the bar's memory keeps growing. A warm-up
# lets GTK fill its caches first; after it, each cycle should give back what it took.
# shellcheck source=../smoke/lib.sh
source "$(dirname "$0")/../smoke/lib.sh"
build=$1
cycles=${2:-60}
warmup=10
# KiB the bar may grow over the measured cycles: allocator slack, not per-cycle growth.
allowed=2048

scenario="hotplug churn: $cycles cycles"
start "$build/tests/bar-host" main,height=30
first=$(outputs | head -1)
expect "$first" 30 30

cycle() {
    local out
    out=$(plug)
    expect "$out" 30 30
    unplug "$out"
}

for _ in $(seq "$warmup"); do cycle; done
sleep 1
before=$(pss)
for _ in $(seq "$cycles"); do cycle; done
sleep 1
after=$(pss)

growth=$((after - before))
echo "PSS after warm-up ${before} KiB, after $cycles cycles ${after} KiB: grew ${growth} KiB" \
    "($((growth / cycles)) KiB a cycle)"
[ "$growth" -le "$allowed" ] || fail "grew ${growth} KiB over $cycles cycles, allowed ${allowed} ($scenario)"
expect "$first" 30 30
ok
