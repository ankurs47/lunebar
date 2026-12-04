#!/bin/bash
# Runs CI's jobs locally in a container like the runner (tools/ci/Containerfile: Ubuntu 26.04,
# CI's packages, no GPU, no session services), so failures show up before a push.
#   tools/ci/local.sh [--ref <rev>] [step...]
# Steps: build unit sanitizers smoke perf (default: all), and valgrind (the nightly leak check,
# a few minutes; only when named). The working tree is tested, tracked and untracked files alike,
# unless --ref names a commit. Needs podman (or docker as podman).
set -euo pipefail
root=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
cd "$root"

ref=
if [ "${1:-}" = --ref ]; then
    ref=$2
    shift 2
fi
steps=${*:-build unit sanitizers smoke perf}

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

    sway_log() { echo "--- sway.log"; tail -20 tools/bench/sway.log 2>/dev/null || true; }
    step() { echo; echo "=== $1"; }

    for s in $STEPS; do
        case $s in
            # One command per line: set -e ignores a failure on the left of &&.
            build)
                step build
                meson setup builddir >/dev/null
                meson compile -C builddir >/dev/null ;;
            unit)
                step unit
                meson test -C builddir --print-errorlogs | grep -E "^ *[0-9]+/|^(Ok|Fail):" ;;
            sanitizers)
                step sanitizers
                meson setup build-asan -Db_sanitize=address,undefined -Db_lundef=false >/dev/null
                meson compile -C build-asan >/dev/null
                ASAN_OPTIONS=detect_leaks=1 meson test -C build-asan --suite unit --print-errorlogs \
                    | grep -E "^ *[0-9]+/|^(Ok|Fail):" ;;
            smoke)
                step smoke
                tools/bench/run.sh meson test -C builddir --suite gtk --print-errorlogs || { sway_log; exit 1; }
                tools/bench/run.sh tests/smoke/bars.sh builddir || { sway_log; exit 1; }
                tools/bench/run.sh tests/smoke/styles.sh builddir || { sway_log; exit 1; } ;;
            perf)
                step perf
                tools/bench/run.sh tests/perf/churn.sh builddir "$CYCLES" || { sway_log; exit 1; }
                tools/bench/run.sh tests/perf/budget.sh builddir || { sway_log; exit 1; } ;;
            valgrind)
                step valgrind
                tools/bench/run.sh tests/perf/valgrind.sh builddir || { sway_log; exit 1; } ;;
            *)
                echo "unknown step: $s (build unit sanitizers smoke perf valgrind)"; exit 2 ;;
        esac
    done
    echo; echo "all passed: $STEPS"
'
