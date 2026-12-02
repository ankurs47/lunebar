#!/bin/bash
# usage: measure.sh <label> <settle_s> <sample_s> -- cmd...
label=$1; settle=$2; sample=$3; shift 4
"$@" >/dev/null 2>&1 &
pid=$!
sleep "$settle"
if ! kill -0 "$pid"2>/dev/null; then echo "$label: exited early"; exit 1; fi
tree() { echo "$pid"; pgrep -P "$pid"; }
cpu() { local t=0; for p in $(tree); do t=$((t + $(awk '{print $14+$15}' "/proc/$p/stat" 2>/dev/null || echo 0))); done; echo "$t"; }
t0=$(cpu); sleep "$sample"; t1=$(cpu)
pss=0; rss=0; for p in $(tree); do pss=$((pss + $(awk '/^Pss:/{print $2}' "/proc/$p/smaps_rollup" 2>/dev/null || echo 0))); rss=$((rss + $(awk '/^Rss:/{print $2}' "/proc/$p/smaps_rollup" 2>/dev/null || echo 0))); done
printf '%s: PSS=%d MB RSS=%d MB CPU=%.2f%% threads=%d children=%d\n' "$label" $((pss/1024)) $((rss/1024)) "$(echo "($t1-$t0)/$(getconf CLK_TCK)/$sample*100" | bc -l)" "$(find "/proc/$pid/task" -mindepth 1 -maxdepth 1 | wc -l)" "$(pgrep -P "$pid" | wc -l)"
kill "$pid"; pkill -P "$pid" 2>/dev/null; wait "$pid" 2>/dev/null
