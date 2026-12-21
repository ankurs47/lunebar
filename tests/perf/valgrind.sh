#!/bin/bash
# The bar under Valgrind's memcheck, inside headless Sway, with a config that imports modules:
#   tools/bench/run.sh tests/perf/valgrind.sh target/debug/lunebar
# Lets the config load, quits the bar with SIGTERM (a clean exit), and fails on any leak Valgrind
# reports (definitely, indirectly or possibly lost) or any memory error, after GLib's and GTK's
# suppressions and tests/perf/valgrind.supp. Slow (a few minutes), so it runs by hand only, where
# debuginfod resolves the libraries' symbols (Fedora); CI runs tests/perf/lsan.sh instead, as
# Ubuntu's libraries have no symbols for the suppressions to match (#112). The full report is in
# $VALGRIND_LOG (default: a temporary file).
# shellcheck source=../smoke/lib.sh
source "$(dirname "$0")/../smoke/lib.sh"
lunebar=$(resolve_bin "${1:-}")
here=$(cd "$(dirname "$0")" && pwd)
report=${VALGRIND_LOG:-$(mktemp)}
config=$(mktemp -d)
trap 'stop; rm -rf "$log" "$config"' EXIT

# A config that exercises the runtime: a static import, a computed try_import, a dynamic import.
mkdir -p "$config/lunebar"
cat >"$config/lunebar/init.js" <<'EOF'
import { hostname, try_import } from 'lunebar';
import { bars } from './bars.js';
const host = await try_import(`hosts/${hostname}.js`);
await import('./extra.js');
export default { bars, ...(host?.default ?? {}) };
EOF
echo "export const bars = { main: { position: 'top' } };" >"$config/lunebar/bars.js"
echo "export const extra = new Array(1000).fill('x').join('');" >"$config/lunebar/extra.js"

scenario="no leaks or memory errors under valgrind"
# gc-friendly makes GLib clear freed memory so stale pointers don't hide leaks.
XDG_CONFIG_HOME=$config G_DEBUG=gc-friendly start \
    valgrind --tool=memcheck --error-exitcode=99 --num-callers=40 \
    --leak-check=full --show-leak-kinds=definite,indirect,possible \
    --errors-for-leak-kinds=definite,indirect,possible \
    --suppressions=/usr/share/glib-2.0/valgrind/glib.supp \
    --suppressions=/usr/share/gtk-4.0/valgrind/gtk.supp \
    --suppressions="$here/valgrind.supp" \
    --log-file="$report" "$lunebar"

# Under valgrind the config takes a while to load.
for _ in $(seq 300); do
    grep -q 'running /' "$log" && break
    alive
    sleep 1
done
grep -q 'running /' "$log" || fail "the config didn't load within 300 s ($scenario)"
# The config can load before the application has started; its bar reserving space means it has,
# so SIGTERM reaches the handler rather than killing the bar.
first=$(outputs | head -1)
y=0
for _ in $(seq 120); do
    read -r y _ <<<"$(area "$first")"
    [ "$y" -gt 0 ] && break
    alive
    sleep 1
done
[ "$y" -gt 0 ] || fail "no bar on $first within 120 s ($scenario)"
quiet

kill -TERM "$pid"
status=0
wait "$pid" || status=$?
pid=
grep -A5 'LEAK SUMMARY' "$report" | sed 's/^==[0-9]*== //'
grep 'ERROR SUMMARY' "$report" | sed 's/^==[0-9]*== //'
[ "$status" -eq 0 ] || fail "valgrind or the bar exited with status $status; report in $report ($scenario)"
echo "ok: $scenario"
