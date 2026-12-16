#!/bin/bash
# The socket and `lunebar msg` (#32) inside headless Sway:
#   tools/bench/run.sh tests/smoke/ipc.sh target/debug
# One bar per display, `msg` commands and their exit statuses, reload, --replace, quit, check.
# shellcheck source=lib.sh
source "$(dirname "$0")/lib.sh"
# Absolute: some scenarios run it from another folder.
lunebar=$(realpath "$1")/lunebar

config=$(mktemp -d)
out=$(mktemp)
trap 'stop; rm -rf "$log" "$out" "$config"' EXIT
dir=$config/lunebar
mkdir -p "$dir"
export XDG_CONFIG_HOME=$config

# Writes init.js with a bar and the handler `$1`, which returns `$2` (a JS expression of `args`).
config_with() {
    cat >"$dir/init.js" <<EOF
import { ipc } from 'lunebar';
ipc.on('$1', (...args) => $2);
export default { bars: { main: { height: 30 } } };
EOF
}

# Runs `lunebar msg "$@"`, its stdout and stderr in $out; returns its status.
msg() {
    local status=0
    "$lunebar" msg "$@" >"$out" 2>&1 || status=$?
    return "$status"
}

# Fails unless `lunebar msg "${@:2}"` exits with status $1.
expect_status() {
    local want=$1 got=0
    shift
    msg "$@" || got=$?
    [ "$got" = "$want" ] || fail "msg $* exited $got, expected $want: $(cat "$out") ($scenario)"
}

# Waits up to 10 s for the bar to answer.
answering() {
    for _ in $(seq 50); do
        msg info && return 0
        sleep 0.2
    done
    alive
    fail "the bar never answered: $(cat "$out") ($scenario)"
}

pid_of_bar() { msg info --json && jq -r .pid "$out"; }

scenario="the bar answers info and runs a handler"
config_with echo "args.join(' ')"
start "$lunebar"
answering
[ "$(pid_of_bar)" = "$pid" ] || fail "info's pid isn't the bar's ($scenario)"
expect_status 0 call echo a b
[ "$(cat "$out")" = "a b" ] || fail "call printed '$(cat "$out")' ($scenario)"
expect_status 0 call
[ "$(cat "$out")" = "echo" ] || fail "call listed '$(cat "$out")' ($scenario)"
ok

scenario="errors exit 1, usage errors 2"
expect_status 1 call nope
grep -q "no handler named 'nope'; handlers: echo" "$out" || fail "$(cat "$out") ($scenario)"
expect_status 2 frobnicate
expect_status 2 info extra
ok

scenario="outputs lists the bar on its output"
expect_status 0 outputs
grep -q "^$(outputs | head -1) .* main$" "$out" || fail "$(cat "$out") ($scenario)"
expect_status 0 services
grep -q "^compositor" "$out" || fail "$(cat "$out") ($scenario)"
ok

scenario="services lists a custom service with its feeds"
cat >"$dir/init.js" <<'EOF'
import { service } from 'lunebar';
service('ticker', ({ feed }) => ({ ticks: feed('tick', ({ ready }) => ready()).state(0) }));
export default { bars: { main: { height: 30 } } };
EOF
# The file watch reloads it; a `msg reload` on top would race that reload and the next scenario's.
for _ in $(seq 50); do msg services && grep -Eq "^ticker +tick +stopped" "$out" && break; sleep 0.2; done
grep -Eq "^ticker +tick +stopped" "$out" || fail "$(cat "$out") ($scenario)"
ok

scenario="open, close and toggle a dropdown by name; it stays open without input"
cat >"$dir/init.js" <<'EOF'
import { dropdown, ipc, w } from 'lunebar';
ipc.on('current', () => dropdown.current.peek() ?? 'none');
export default {
    bars: { main: { height: 30, left: [w.button('C', { name: 'clock', dropdown: () => w.label('hi') })] } },
};
EOF
# The file watch reloads it; a `msg reload` on top would race that reload, which closes dropdowns.
for _ in $(seq 50); do msg call current && break; sleep 0.2; done
expect_status 0 call current
first=$(outputs | head -1)
expect_status 0 toggle clock --output "$first"
# A popup grab refused for lack of an input serial would dismiss it at once.
sleep 1
expect_status 0 call current
[ "$(cat "$out")" = clock ] || fail "open is '$(cat "$out")' ($scenario)"
expect_status 0 close
expect_status 0 call current
[ "$(cat "$out")" = none ] || fail "after close, open is '$(cat "$out")' ($scenario)"
expect_status 0 open clock
expect_status 0 toggle clock
expect_status 0 call current
[ "$(cat "$out")" = none ] || fail "after toggle, open is '$(cat "$out")' ($scenario)"
expect_status 1 toggle clok
grep -q "no dropdown named 'clok' (did you mean 'clock'?); dropdowns: clock" "$out" ||
    fail "$(cat "$out") ($scenario)"
expect_status 1 open clock --output nowhere
expect_status 2 open
expect_status 2 open clock --output
ok

scenario="a second bar on the display is refused"
status=0
"$lunebar" 2>"$out" || status=$?
[ "$status" = 1 ] || fail "exited $status ($scenario)"
grep -q "already running on this display (pid $pid)" "$out" || fail "$(cat "$out") ($scenario)"
ok

scenario="reload reports a broken config and keeps the running one"
echo "export default { bars: { main: { positon: 'top' } } };" >"$dir/init.js"
expect_status 1 reload
grep -q "positon" "$out" || fail "no error about the key: $(cat "$out") ($scenario)"
config_with greet "'hello'"
expect_status 0 reload
expect_status 0 call greet
[ "$(cat "$out")" = "hello" ] || fail "call printed '$(cat "$out")' ($scenario)"
ok

scenario="--replace takes over from the running bar"
# Not `start`, which would stop the running bar first. A relative --config is made absolute.
old=$pid
(cd "$config" && exec "$lunebar" --config lunebar --replace) 2>>"$log" &
pid=$!
status=0
wait "$old" || status=$?
[ "$status" = 0 ] || fail "the old bar exited $status ($scenario)"
answering
[ "$(pid_of_bar)" = "$pid" ] || fail "the new bar doesn't answer ($scenario)"
[ "$(jq -r .config_dir "$out")" = "$(realpath "$dir")" ] ||
    fail "config_dir is $(jq -r .config_dir "$out") ($scenario)"
expect_status 0 call greet
ok

scenario="quit replies, then the bar exits and its socket goes"
expect_status 0 quit
for _ in $(seq 25); do kill -0 "$pid" 2>/dev/null || break; sleep 0.2; done
kill -0 "$pid" 2>/dev/null && fail "still running ($scenario)"
status=0
wait "$pid" || status=$?
pid=
[ "$status" = 0 ] || fail "exited $status ($scenario)"
expect_status 3 info
echo "ok: $scenario"

scenario="check exits 0 for a config that loads, 1 with its errors otherwise"
(cd "$config" && "$lunebar" check lunebar) >"$out" 2>&1 || fail "$(cat "$out") ($scenario)"
echo "export default { bars: { main: { positon: 'top' } } };" >"$dir/init.js"
status=0
"$lunebar" check "$dir" >"$out" 2>&1 || status=$?
[ "$status" = 1 ] || fail "exited $status ($scenario)"
grep -q "init.js: bars.main.positon: unknown key" "$out" || fail "$(cat "$out") ($scenario)"
echo "ok: $scenario"
