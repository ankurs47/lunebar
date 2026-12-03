#!/bin/bash
# usage: measure.sh <label> <settle_s> <sample_s> -- cmd...
# Memory (PSS, RSS) and CPU of cmd's whole process tree, children and grandchildren included.
# CPU also counts children that exited during the sample (the parent's cutime/cstime).
label=$1; settle=$2; sample=$3; shift 4
"$@" >/dev/null 2>&1 &
pid=$!
sleep "$settle"
if ! kill -0 "$pid" 2>/dev/null; then echo "$label: exited early"; exit 1; fi
tree() { local p=$1 c; echo "$p"; for c in $(pgrep -P "$p"); do tree "$c"; done; }
# utime+stime of every live process, plus cutime+cstime of the root for reaped children. Live
# processes' own cutime/cstime would double count once their children are walked too.
cpu() {
  local t p
  t=$(awk '{print $16+$17}' "/proc/$pid/stat" 2>/dev/null || echo 0)
  for p in $(tree "$pid"); do t=$((t + $(awk '{print $14+$15}' "/proc/$p/stat" 2>/dev/null || echo 0))); done
  echo "$t"
}
t0=$(cpu); sleep "$sample"; t1=$(cpu)
procs=$(tree "$pid")
pss=0; rss=0
for p in $procs; do
  pss=$((pss + $(awk '/^Pss:/{print $2}' "/proc/$p/smaps_rollup" 2>/dev/null || echo 0)))
  rss=$((rss + $(awk '/^Rss:/{print $2}' "/proc/$p/smaps_rollup" 2>/dev/null || echo 0)))
done
printf '%s: PSS=%d MB RSS=%d MB CPU=%.2f%% threads=%d processes=%d\n' "$label" $((pss / 1024)) $((rss / 1024)) \
  "$(echo "($t1-$t0)/$(getconf CLK_TCK)/$sample*100" | bc -l)" \
  "$(find "/proc/$pid/task" -mindepth 1 -maxdepth 1 | wc -l)" "$(echo "$procs" | wc -w)"
for p in $procs; do kill "$p" 2>/dev/null; done
wait "$pid" 2>/dev/null
exit 0
