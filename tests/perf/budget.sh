#!/bin/bash
# Performance budget for the bar as shipped, inside headless Sway:
#   tools/bench/run.sh tests/perf/budget.sh target/release/lunebar
# Fails when startup, idle memory or idle CPU go over budget. Headless figures run low (no real
# GPU, nothing on the bar yet), so these are regression tripwires, not R9's targets; tighten or
# loosen them in the PR that changes what the bar does, with the measurements.
# shellcheck source=../smoke/lib.sh
source "$(dirname "$0")/../smoke/lib.sh"
lunebar=$(resolve_bin "${1:-}")

startup_ms=1500  # launch to the exclusive zone in place
# The idle default bar takes about 40 MiB in headless Sway on CI (39 before w.bluetooth, #93).
# The C++ host maps gtkmm and giomm too (about 9 MiB of PSS more on a release build), so its CI
# job sets LUNEBAR_BUDGET_PSS_MIB.
pss_kib=$((${LUNEBAR_BUDGET_PSS_MIB:-42} * 1024))
cpu_pct=1        # idle, over the sample

first=$(outputs | head -1)

scenario="startup under ${startup_ms} ms"
t0=$(date +%s%N)
start "$lunebar"
y=0
while [ "$y" -eq 0 ]; do
    read -r y _ <<<"$(area "$first")"
    [ $((($(date +%s%N) - t0) / 1000000)) -le $((startup_ms * 3)) ] || fail "no bar ($scenario)"
done
elapsed=$((($(date +%s%N) - t0) / 1000000))
echo "startup: ${elapsed} ms"
[ "$elapsed" -le "$startup_ms" ] || fail "took ${elapsed} ms ($scenario)"
ok

scenario="idle memory and CPU"
sleep 3
ticks() { awk '{ print $14 + $15 }' "/proc/$pid/stat"; }
c0=$(ticks)
sleep 5
c1=$(ticks)
cpu=$(echo "($c1 - $c0) * 100 / $(getconf CLK_TCK) / 5" | bc -l)
mem=$(pss)
printf 'idle: PSS %d MiB, CPU %.2f%%\n' $((mem / 1024)) "$cpu"
[ "$mem" -le "$pss_kib" ] || fail "PSS ${mem} KiB over ${pss_kib} ($scenario)"
[ "$(echo "$cpu <= $cpu_pct" | bc)" -eq 1 ] || fail "CPU ${cpu}% over ${cpu_pct}% ($scenario)"
ok
