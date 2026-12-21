#!/bin/bash
# Runs CI's jobs locally in a container like the runner (tools/ci/Containerfile: Ubuntu 26.04,
# CI's packages, no GPU, no session services), so failures show up before a push.
#   tools/ci/local.sh [--ref <rev>] [step...]
# Steps: build test sanitizers smoke perf (default: all). The working tree is tested, tracked and
# untracked files alike, unless --ref names a commit. Needs podman (or docker as podman).
set -euo pipefail
root=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
cd "$root"

ref=
if [ "${1:-}" = --ref ]; then
    ref=$2
    shift 2
fi
steps=${*:-build test sanitizers smoke perf}

image=lunebar-ci
podman build --quiet --tag "$image" tools/ci >/dev/null

if [ -n "$ref" ]; then
    source_tar() { git archive "$ref"; }
else
    source_tar() { git ls-files -z --cached --others --exclude-standard | tar --null -T - -c; }
fi

echo "running: $steps (${ref:-working tree})"
source_tar | podman run --rm -i --env STEPS="$steps" --env CYCLES="${CYCLES:-60}" "$image" bash -c '
    set -euo pipefail
    mkdir -p -m 700 "$XDG_RUNTIME_DIR"
    mkdir src && tar -x -C src && cd src
    export CI=1 CARGO_TERM_COLOR=never
    # CI runners have a system bus with logind but without NetworkManager, UPower or
    # power-profiles-daemon: a private bus with a mock logind matches, so the bar does not warn.
    DBUS_SYSTEM_BUS_ADDRESS=$(dbus-daemon --config-file=tests/smoke/session-bus.conf --fork \
        --print-address=1)
    export DBUS_SYSTEM_BUS_ADDRESS
    python3 -m dbusmock --system --template logind >/dev/null &
    gdbus wait --system --timeout 10 org.freedesktop.login1

    sway_log() { echo "--- sway.log"; tail -20 tools/bench/sway.log 2>/dev/null || true; }
    step() { echo; echo "=== $1"; }

    for s in $STEPS; do
        case $s in
            build)
                step build
                cargo fmt --check
                cargo clippy -q --all-targets -- -D warnings
                cargo build -q --release ;;
            test)
                step test
                cargo test -q 2>&1 | grep -E "^test result|FAILED|panicked" ;;
            sanitizers)
                step sanitizers
                RUSTFLAGS=-Zsanitizer=address cargo +nightly test -q --lib \
                    --target x86_64-unknown-linux-gnu 2>&1 | grep -E "^test result|FAILED|ERROR"
                RUSTFLAGS=-Zsanitizer=address cargo +nightly build -q \
                    --target x86_64-unknown-linux-gnu
                tools/bench/run.sh tests/perf/lsan.sh target/x86_64-unknown-linux-gnu/debug/lunebar \
                    || { sway_log; exit 1; } ;;
            smoke)
                step smoke
                # Compiled before Sway starts, as in CI.
                cargo build -q --release
                cargo test -q --release --no-run --test styles
                tools/bench/run.sh tests/js/run.py target/release/lunebar || { sway_log; exit 1; }
                tools/bench/run.sh tests/smoke/bars.sh target/release/lunebar || { sway_log; exit 1; }
                tools/bench/run.sh cargo test -q --release --test styles || { sway_log; exit 1; }
                tools/bench/run.sh tests/smoke/styles.sh target/release/lunebar || { sway_log; exit 1; }
                tools/bench/run.sh tests/smoke/screenshots.sh target/release/lunebar || { sway_log; exit 1; }
                tools/bench/run.sh tests/smoke/ipc.sh target/release/lunebar || { sway_log; exit 1; } ;;
            perf)
                step perf
                tools/bench/run.sh tests/perf/churn.sh target/release/lunebar "$CYCLES" || { sway_log; exit 1; }
                tools/bench/run.sh tests/perf/budget.sh target/release/lunebar || { sway_log; exit 1; } ;;
            *)
                echo "unknown step: $s (build test sanitizers smoke perf)"; exit 2 ;;
        esac
    done
    echo; echo "all passed: $STEPS"
'
