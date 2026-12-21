#!/bin/bash
# The bar built with AddressSanitizer, inside headless Sway, with a config that imports modules:
#   RUSTFLAGS=-Zsanitizer=address cargo +nightly build --target x86_64-unknown-linux-gnu
#   tools/bench/run.sh tests/perf/lsan.sh target/x86_64-unknown-linux-gnu/debug/lunebar
# Lets the config load, quits the bar with SIGTERM (a clean exit), and fails on any leak
# LeakSanitizer reports or any memory error, after tests/perf/lsan.supp.
# shellcheck source=../smoke/lib.sh
source "$(dirname "$0")/../smoke/lib.sh"
lunebar=$(resolve_bin "${1:-}")
here=$(cd "$(dirname "$0")" && pwd)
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

scenario="no leaks or memory errors under LeakSanitizer"
# gc-friendly makes GLib clear freed memory so stale pointers don't hide leaks.
XDG_CONFIG_HOME=$config G_DEBUG=gc-friendly ASAN_OPTIONS=detect_leaks=1 \
    LSAN_OPTIONS="suppressions=$here/lsan.supp:print_suppressions=0" \
    start "$lunebar"

logged 'running /'
# The config can load before the application has started; its bar reserving space means it has,
# so SIGTERM reaches the handler rather than killing the bar.
first=$(outputs | head -1)
reserved() {
    local y
    alive
    read -r y _ <<<"$(area "$first")"
    [ "${y:-0}" -gt 0 ]
}
eventually reserved || fail "no bar on $first within 10 s ($scenario)"
quiet

kill -TERM "$pid"
status=0
wait "$pid" || status=$?
pid=
# AddressSanitizer turns a clean exit with leaks into status 1; its report is in the bar log.
[ "$status" -eq 0 ] || fail "leaks, or the bar quit with status $status ($scenario)"
echo "ok: $scenario"
