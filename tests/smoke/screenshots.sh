#!/bin/bash
# CSS screenshot tests (#61) inside headless Sway:
#   tools/bench/run.sh tests/smoke/screenshots.sh target/release/lunebar [out]
# Each folder in screenshots/ is a config; the output it draws is compared with
# screenshots/<name>.png. Every capture goes to `out` (default: a temporary folder, removed
# after), with a mask of the changed pixels beside each failure.
#
# The references are CI's captures (architecture.md, "Tests"): to add or update one, push; the
# failed smoke job keeps its captures in the `screenshots` artifact, and `tools/ci/screenshots.sh`
# copies them over the references.
# shellcheck source=lib.sh
source "$(dirname "$0")/lib.sh"
lunebar=$(resolve_bin "${1:-}")
cases=$(dirname "$0")/screenshots

home=$(mktemp -d)
out=${2:-$home/out}
mkdir -p "$out"
trap 'stop; rm -rf "$log" "$home"' EXIT

# lib.sh picks cairo, which draws the same without a GPU; with no animations a frame settles.
# Settings come from settings.ini alone: a desktop's settings portal would bring its fonts.
export GDK_DEBUG=no-portals
export XDG_CONFIG_HOME=$home/config
mkdir -p "$XDG_CONFIG_HOME/gtk-4.0"
cat >"$XDG_CONFIG_HOME/gtk-4.0/settings.ini" <<INI
[Settings]
gtk-enable-animations=false
gtk-font-name=DejaVu Sans 11
INI

# A pixel has changed when a channel moves more than `fuzz`; a test fails past `allowed` of them:
# a moved border or a new colour fails, a library's antialiasing change doesn't.
fuzz=10%
allowed=100

output=$(outputs | head -1)
swaymsg -q output "$output" resolution 800x400

# shellcheck disable=SC2329 # called through `eventually`
reserves() { [ "$(area "$output" | cut -d' ' -f2)" != 0 ]; }

# Waits up to 10 s for the bar to reserve its zone.
reserved() {
    eventually reserves && return 0
    alive
    fail "the bar reserved no space ($scenario)"
}

# Captures the output into $1 once two frames in a row match (up to 10 s).
settled() {
    local previous=$home/previous.png
    grim -o "$output" "$previous"
    for _ in $(seq 50); do
        sleep 0.2
        grim -o "$output" "$1"
        cmp -s "$previous" "$1" && return 0
        mv "$1" "$previous"
    done
    fail "the output never settled ($scenario)"
}

# Whether the output, captured into $2, differs from the capture in $1.
# shellcheck disable=SC2329 # called through `eventually`
differs() { grim -o "$output" "$2" && ! cmp -s "$1" "$2"; }

# Waits up to 10 s for the output to differ from the capture in $1.
redrawn() {
    eventually differs "$1" "$home/now.png" && return 0
    fail "the output never changed ($scenario)"
}

size() { magick identify -format '%wx%h' "$1"; }

# The number of changed pixels between two images of one size; their mask goes to $3.
changed() {
    magick "$1" "$2" -alpha off -compose difference -composite -separate \
        -evaluate-sequence max -threshold "$fuzz" -write "$3" -format '%[fx:round(mean*w*h)]' info:
}

failed=0

# Draws the config in screenshots/$1 and compares it; `$2` names a dropdown to open first.
check() {
    local name=$1 dropdown=${2:-} shot=$out/$1.png want=$cases/$1.png mask=$out/$1.mask.png n
    scenario="screenshot $name"
    start "$lunebar" --config "$cases/$name"
    reserved
    settled "$shot"
    if [ -n "$dropdown" ]; then
        "$lunebar" msg open "$dropdown" >/dev/null || fail "could not open $dropdown ($scenario)"
        redrawn "$shot"
        settled "$shot"
    fi
    alive
    quiet
    if [ ! -f "$want" ]; then
        echo "FAIL: $scenario: no reference $want"
        failed=1
    elif [ "$(size "$want")" != "$(size "$shot")" ]; then
        echo "FAIL: $scenario: $(size "$shot"), the reference $(size "$want")"
        failed=1
    else
        n=$(changed "$want" "$shot" "$mask")
        if ((n > allowed)); then
            echo "FAIL: $scenario: $n pixels changed, $allowed allowed"
            failed=1
        else
            rm "$mask"
            echo "ok: $scenario ($n pixels changed)"
        fi
    fi
}

check bar
check dropdown menu
exit "$failed"
