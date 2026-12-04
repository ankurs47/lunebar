#!/bin/bash
# Bars per output (#21) inside headless Sway:
#   tools/bench/run.sh tests/smoke/bars.sh builddir
# bar-host (bar_host.vala) runs bars from specs given as arguments; the last scenario runs the
# real lunebar binary. Checks read each bar's exclusive zone through Sway (lib.sh, `area`).
# shellcheck source=lib.sh
source "$(dirname "$0")/lib.sh"
build=$1
host=$build/tests/bar-host
lunebar=$build/src/lunebar

first=$(outputs | head -1)

scenario="top bar, fixed height"
start "$host" main,height=30
expect "$first" 30 30
ok

scenario="bottom bar"
start "$host" main,position=bottom,height=30
expect "$first" 0 30
ok

scenario="both vertical margins add to the zone"
start "$host" main,height=30,margin=4
expect "$first" 38 38
start "$host" main,height=30,margin_bottom=4
expect "$first" 34 34
start "$host" main,position=bottom,height=30,margin_top=4
expect "$first" 0 34
ok

scenario="top and bottom bars on one output"
start "$host" top,height=30 bottom,position=bottom,height=20
expect "$first" 30 50
ok

scenario="non-exclusive bar reserves nothing"
start "$host" top,height=30 overlay,height=20,exclusive=false
expect "$first" 30 30
ok

second=$(plug)
[ -n "$second" ] || fail "create_output added no output"

scenario="output glob picks one output"
start "$host" main,height=30,output="$second"
expect "$second" 30 30
expect "$first" 0 0
ok

scenario="no bar matches: one warning naming the outputs"
start "$host" main,height=30,output=DP-*
sleep 1
alive
grep -q "no bar matches any connected output: .*$first" "$log" || fail "no warning ($scenario)"
[ "$(grep -c 'no bar matches' "$log")" -eq 1 ] || fail "warned more than once ($scenario)"
echo "ok: $scenario"

scenario="hotplug: one bar per output, kept through unplugging everything"
start "$host" main,height=30
expect "$first" 30 30
expect "$second" 30 30
unplug "$second"
sleep 0.5
expect "$first" 30 30
unplug "$first"
sleep 0.5
alive
third=$(plug)
expect "$third" 30 30
fourth=$(plug)
expect "$fourth" 30 30
expect "$third" 30 30
ok

scenario="lunebar runs the default config's bar"
start "$lunebar"
y=0
for _ in $(seq 50); do
    read -r y _ <<<"$(area "$third")"
    [ "$y" -gt 0 ] && break
    sleep 0.2
done
[ "$y" -gt 0 ] || fail "no bar on $third ($scenario)"
expect "$fourth" "$y" "$y"
ok

scenario="lunebar places the config's bars, owned per output"
config=$(mktemp -d)
trap 'stop; rm -rf "$log" "$config"' EXIT
mkdir "$config/lunebar"
cat >"$config/lunebar/init.js" <<EOF
import { on_cleanup } from 'lunebar';
export default {
    bars: {
        main: {
            height: 30,
            center: [({ output }) => {
                on_cleanup(() => console.log(\`cleanup \${output.connector}\`));
                return output.connector;
            }],
        },
        low: { output: '$fourth', position: 'bottom', height: 20 },
    },
};
EOF
XDG_CONFIG_HOME=$config start "$lunebar"
expect "$third" 30 30
expect "$fourth" 30 50
unplug "$fourth"
for _ in $(seq 25); do
    grep -q "cleanup $fourth" "$log" && break
    sleep 0.2
done
grep -q "cleanup $fourth" "$log" || fail "the unplugged output's bar kept its owner ($scenario)"
grep -q "cleanup $third" "$log" && fail "the other output's bar lost its owner ($scenario)"
ok

scenario="SIGTERM quits lunebar cleanly"
kill -TERM "$pid"
for _ in $(seq 25); do
    kill -0 "$pid" 2>/dev/null || break
    sleep 0.2
done
kill -0 "$pid" 2>/dev/null && fail "still running 5 s after SIGTERM ($scenario)"
status=0
wait "$pid" || status=$?
pid=
[ "$status" -eq 0 ] || fail "exited with status $status ($scenario)"
quiet
echo "ok: $scenario"
