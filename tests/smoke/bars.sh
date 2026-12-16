#!/bin/bash
# Bars per output (#21) and config reload (#28) inside headless Sway:
#   tools/bench/run.sh tests/smoke/bars.sh target/debug
# Each scenario writes an init.js and runs the real binary on it. Checks read each bar's exclusive
# zone through Sway (lib.sh, `area`).
# shellcheck source=lib.sh
source "$(dirname "$0")/lib.sh"
lunebar=$1/lunebar

config=$(mktemp -d)
trap 'stop; rm -rf "$log" "$config"' EXIT
dir=$config/lunebar
mkdir -p "$dir"

# Runs lunebar on a config whose bars are the JS object literal `$1`.
bars() {
    echo "export default { bars: $1 };" >"$dir/init.js"
    XDG_CONFIG_HOME=$config start "$lunebar"
}

first=$(outputs | head -1)

scenario="top bar, fixed height"
bars "{ main: { height: 30 } }"
expect "$first" 30 30
ok

scenario="the Sway backend follows workspaces and binding modes over IPC (#97, #33)"
cat >"$dir/init.js" <<'EOF'
import { caps, effect, svc } from 'lunebar';
console.log(`caps: modes ${caps.modes}, move_windows ${caps.move_windows}, blur ${caps.blur}`);
effect(() => {
    const focused = svc.compositor.workspaces.get().find((w) => w.focused.get());
    console.log(`focused workspace: ${focused?.name.get()}`);
});
effect(() => console.log(`mode: ${svc.compositor.mode.get()}`));
export default { bars: { main: { height: 30 } } };
EOF
XDG_CONFIG_HOME=$config start "$lunebar"
expect "$first" 30 30
logged "sway backend; missing: columns, overview, blur, popup_keys, entry_keys"
logged "caps: modes true, move_windows true, blur false"
before=$(swaymsg -t get_workspaces | jq -r '.[] | select(.focused) | .name')
logged "focused workspace: $before"
swaymsg -q workspace lunebar-smoke
logged "focused workspace: lunebar-smoke"
swaymsg -q mode smoke
logged "mode: smoke"
swaymsg -q mode default
logged "mode: null"
swaymsg -q workspace "$before"
logged "focused workspace: $before\$"
ok

scenario="the generic backend probes Sway's globals before the config runs (#30)"
cat >"$dir/init.js" <<'EOF'
import { caps } from 'lunebar';
console.log(`caps: workspaces ${caps.workspaces}, windows ${caps.windows}, blur ${caps.blur}`);
export default { bars: { main: { height: 30 } } };
EOF
LUNEBAR_BACKEND=generic XDG_CONFIG_HOME=$config start "$lunebar"
expect "$first" 30 30
# Sway 1.12 added ext-workspace (CI's Ubuntu has 1.11); foreign-toplevel is in both.
summary=$(grep -o "generic backend; missing: [^;]*" "$log") || fail "no summary ($scenario)"
missing=", ${summary#*missing: },"
case "$missing" in *", workspaces,"*) has_workspaces=false ;; *) has_workspaces=true ;; esac
case "$missing" in *", windows,"*) fail "windows missing: $summary ($scenario)" ;; esac
grep -q "caps: workspaces $has_workspaces, windows true, blur false" "$log" ||
    fail "bar.caps disagrees with '$summary' ($scenario)"
ok

scenario="LUNEBAR_CAPS turns capabilities off, and their lists empty"
# Sway 1.12 has a workspace to empty; on 1.11, windows still turns false.
LUNEBAR_BACKEND=generic LUNEBAR_CAPS=-workspaces,-windows XDG_CONFIG_HOME=$config start "$lunebar"
expect "$first" 30 30
grep -q "generic backend; missing: workspaces, windows, .*; 0 workspaces, 0 windows" "$log" ||
    fail "still on ($scenario)"
grep -q "caps: workspaces false, windows false" "$log" || fail "bar.caps ($scenario)"
ok

scenario="bottom bar"
bars "{ main: { position: 'bottom', height: 30 } }"
expect "$first" 0 30
ok

scenario="both vertical margins add to the zone"
bars "{ main: { height: 30, margin: 4 } }"
expect "$first" 38 38
bars "{ main: { height: 30, margin: { bottom: 4 } } }"
expect "$first" 34 34
bars "{ main: { position: 'bottom', height: 30, margin: { top: 4 } } }"
expect "$first" 0 34
ok

scenario="top and bottom bars on one output"
bars "{ top: { height: 30 }, bottom: { position: 'bottom', height: 20 } }"
expect "$first" 30 50
ok

scenario="non-exclusive bar reserves nothing"
bars "{ top: { height: 30 }, overlay: { height: 20, exclusive: false } }"
expect "$first" 30 30
ok

second=$(plug)
[ -n "$second" ] || fail "create_output added no output"

scenario="output glob picks one output"
bars "{ main: { height: 30, output: '$second' } }"
expect "$second" 30 30
expect "$first" 0 0
ok

scenario="no bar matches: one warning naming the outputs"
bars "{ main: { height: 30, output: 'DP-*' } }"
sleep 1
alive
grep -q "no bar matches any connected output: .*$first" "$log" || fail "no warning ($scenario)"
[ "$(grep -c 'no bar matches' "$log")" -eq 1 ] || fail "warned more than once ($scenario)"
echo "ok: $scenario"

scenario="hotplug: one bar per output, kept through unplugging everything"
bars "{ main: { height: 30 } }"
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

scenario="lunebar runs the default config's bar without an init.js: workspaces, focused window, clock, weather, power profile, volume, battery and power menu (#31, #38, #39, #40)"
rm "$dir/init.js"
XDG_CONFIG_HOME=$config start "$lunebar"
expect "$third" 34 34
sleep 1
# The built-ins are JS like a config's, so their errors would log under `config`.
if grep -E '^[0-9:.]+ E ' "$log"; then fail "the default config logged errors ($scenario)"; fi
ok

scenario="the config's bars, owned per output"
cat >"$dir/init.js" <<EOF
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

scenario="an edit reloads the config in the same process"
running=$pid
echo "export default { bars: { main: { height: 40 } } };" >"$dir/init.js"
expect "$third" 40 40
[ "$pid" = "$running" ] || fail "the bar restarted ($scenario)"
grep -q "running $dir/init.js" "$log" || fail "no 'running' line ($scenario)"
ok

scenario="a broken edit keeps the running config"
echo "export default { bars: { main: { height: 'tall' } } };" >"$dir/init.js"
for _ in $(seq 25); do
    grep -q "bars.main.height: expected a whole number" "$log" && break
    sleep 0.2
done
grep -q "bars.main.height: expected a whole number" "$log" || fail "no error for the bad edit ($scenario)"
sleep 0.5
expect "$third" 40 40
alive
echo "ok: $scenario"

scenario="fixing it applies it"
echo "export default { bars: { main: { height: 24 } } };" >"$dir/init.js"
expect "$third" 24 24
[ "$pid" = "$running" ] || fail "the bar restarted ($scenario)"
alive
echo "ok: $scenario"

scenario="an imported module's edit reloads too"
echo "export const height = 26;" >"$dir/size.js"
echo "import { height } from './size.js'; export default { bars: { main: { height } } };" >"$dir/init.js"
expect "$third" 26 26
echo "export const height = 28;" >"$dir/size.js"
expect "$third" 28 28
alive
echo "ok: $scenario"

scenario="SIGHUP reloads"
kill -HUP "$pid"
sleep 1
expect "$third" 28 28
alive
echo "ok: $scenario"

scenario="msg bar hide unmaps a bar until shown, across a reload (#52)"
bars "{ main: { height: 30 } }"
expect "$third" 30 30
"$lunebar" msg bar hide main --output "$third" || fail "msg bar hide failed ($scenario)"
expect "$third" 0 0
"$lunebar" msg outputs | grep -q "main (hidden)" || fail "outputs doesn't say hidden ($scenario)"
"$lunebar" msg reload || fail "msg reload failed ($scenario)"
sleep 0.5
expect "$third" 0 0
"$lunebar" msg bar toggle || fail "msg bar toggle failed ($scenario)"
expect "$third" 30 30
"$lunebar" msg bar hide nope 2>/dev/null && fail "an unknown bar hid ($scenario)"
ok

scenario="msg bar during a reload names a bar the reload adds (#52)"
cat >"$dir/init.js" <<'EOF'
await new Promise((resolve) => setTimeout(resolve, 1000));
export default { bars: { main: { height: 30 }, side: { height: 20 } } };
EOF
"$lunebar" msg reload &
reloading=$!
sleep 0.3
"$lunebar" msg bar hide side || fail "msg bar hide side failed ($scenario)"
wait "$reloading" || fail "msg reload failed ($scenario)"
expect "$third" 30 30
ok

scenario="hide_on_fullscreen hides the bar while its output shows a fullscreen window (#52)"
bars "{ main: { height: 30, hide_on_fullscreen: true } }"
expect "$third" 30 30
swaymsg -q exec "foot -a lunebar-smoke"
for _ in $(seq 50); do
    swaymsg -t get_tree | grep -q '"app_id": "lunebar-smoke"' && break
    sleep 0.2
done
swaymsg -q '[app_id="lunebar-smoke"] fullscreen enable'
expect "$third" 0 0
swaymsg -q '[app_id="lunebar-smoke"] fullscreen disable'
expect "$third" 30 30
swaymsg -q '[app_id="lunebar-smoke"] kill'
ok

scenario="SIGTERM quits lunebar cleanly"
bars "{ main: { height: 30 } }"
expect "$third" 30 30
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
