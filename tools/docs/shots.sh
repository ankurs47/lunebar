#!/bin/bash
# Takes the docs' screenshots: every tools/docs/shots/examples/*.js (or the ones named) rendered by
# render.js in headless Sway over dummy data (world.js), once per color scheme, into
# docs/shots/<name>-<light|dark>.png at twice the size. Needs grim and ImageMagick.
#
# Usage: tools/docs/shots.sh [example ...]   (run from anywhere; builds nothing: cargo build first)
set -euo pipefail
root=$(cd "$(dirname "$0")/../.." && pwd)
if [ "${1:-}" != "--inside" ]; then
  : "${XDG_RUNTIME_DIR:?must be set}"
  exec env CI=1 "$root/tools/bench/run.sh" "$0" --inside "$@"
fi
shift
cd "$root"
mkdir -p docs/shots
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
names=("$@")
[ ${#names[@]} -eq 0 ] && mapfile -t names < <(find tools/docs/shots/examples -name '*.js' -printf '%f\n' | sed 's|\.js$||' | sort)
# Stand-ins for a wallpaper, so a translucent bar and a dropdown's edge read as they do on a desktop.
declare -A BACKGROUND=([light]='#cfd6e6' [dark]='#232838')
# tools/bench/sway.conf makes the output 2560x1440, so 1280x720 at scale 2; the bar is 640 wide.
WIDTH=1280 # the bar's 640 logical pixels, at twice the size
BAR=68

# The bar's strip and whatever hangs below it (a dropdown), cut from the screenshot's top.
crop_to_content() { # in background out
  local box rows
  # The bounding box of what differs from the background below the bar: "WxH+X+Y", 0x0 when none.
  box=$(magick "$1" -crop "${WIDTH}x+0+${BAR}" +repage -fuzz 3% -format '%@' info: 2>/dev/null || true)
  rows=$(echo "${box:-0x0+0+0}" | awk -F'[x+]' '$1 == 0 || $2 == 0 { print 0; next } { print $2 + $4 }')
  magick "$1" -crop "${WIDTH}x$((BAR + rows))+0+0" +repage "$3"
}

shoot() { # name scheme
  local name=$1 scheme=$2 cfg="$work/$2" ready="$work/$1-$2.ready" done="$work/$1-$2.done" pid
  mkdir -p "$cfg/gtk-4.0" "$cfg/lunebar"
  printf '[Settings]\ngtk-interface-color-scheme=%s\n' "$scheme" >"$cfg/gtk-4.0/settings.ini"
  swaymsg output '*' bg "${BACKGROUND[$scheme]}" solid_color >/dev/null
  swaymsg output '*' scale 2 >/dev/null
  TZ=UTC LANG=C.UTF-8 GDK_DEBUG=no-portals XDG_CONFIG_HOME="$cfg" LUNEBAR_SHOT="$root/tools/docs/shots/examples/$name.js" \
    LUNEBAR_SHOT_CONFIG="$cfg/lunebar" LUNEBAR_SHOT_READY="$ready" LUNEBAR_SHOT_DONE="$done" \
    "$root/target/debug/lunebar" --test tools/docs/shots/render.js >"$work/$name.log" 2>&1 &
  pid=$!
  for _ in $(seq 100); do [ -f "$ready" ] && break; kill -0 "$pid" 2>/dev/null || break; sleep 0.1; done
  if [ ! -f "$ready" ]; then
    tail -5 "$work/$name.log"; echo "$name: never ready" >&2; kill "$pid" 2>/dev/null || true; return 1
  fi
  grim -g "320,0 640x400" "$work/$name-$scheme.png"
  : >"$done"
  wait "$pid" || true
  crop_to_content "$work/$name-$scheme.png" "${BACKGROUND[$scheme]}" "docs/shots/$name-$scheme.png"
}

for name in "${names[@]}"; do
  for scheme in light dark; do shoot "$name" "$scheme"; done
done
echo "shots: ${#names[@]} example(s) in docs/shots"
