#!/bin/bash
# Takes the docs' screenshots: every tools/docs/shots/examples/*.js (or the ones named) rendered by
# render.js in headless Sway over dummy data (world.js) and the default theme, once per color
# scheme, into docs/shots/<name>-<light|dark>.png at twice the size. Needs grim and ImageMagick.
#
# Needs unprivileged user namespaces (unshare --map-root-user); Ubuntu 23.10 and later turn them off
# by default (sysctl kernel.apparmor_restrict_unprivileged_userns=0 allows them).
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
pid=
trap '[ -n "$pid" ] && kill "$pid" 2>/dev/null; rm -rf "$work"' EXIT
names=("$@")
[ ${#names[@]} -eq 0 ] && mapfile -t names < <(grep -L '^// shot: none' tools/docs/shots/examples/*.js | xargs -n1 basename | sed 's|\.js$||' | sort)
# Stand-ins for a wallpaper, so a translucent bar and a dropdown's edge read as they do on a desktop.
declare -A BACKGROUND=([light]='#cfd6e6' [dark]='#232838')
SCALE=2
BAR_WIDTH=640 # logical pixels; render.js gives the bar's window this width and a height of BAR_HEIGHT
BAR_HEIGHT=34
SHOT_HEIGHT=720 # the logical pixels under the top edge that are captured

# The output's width in logical pixels (sway reports the scaled rect), to center the capture on the bar.
output_width() { swaymsg -t get_outputs | jq -r '.[0].rect.width'; }

# The bar's strip and whatever hangs below it (a dropdown), or for a panel the dropdown alone with
# room around it for its shadow, cut from the capture: crop_to_content in out mode.
crop_to_content() {
  local bar=$((BAR_HEIGHT * SCALE)) width=$((BAR_WIDTH * SCALE)) pad=$((12 * SCALE)) box w h x y
  if [ "$3" = bar ]; then magick "$1" -crop "${width}x${bar}+0+0" +repage -strip -define png:compression-level=9 "$2"; return; fi
  # The bounding box of what differs from the background below the bar: "WxH+X+Y".
  box=$(magick "$1" -crop "${width}x+0+${bar}" +repage -fuzz 3% -format '%@' info: 2>/dev/null || true)
  IFS='x+' read -r w h x y <<<"${box:-0x0+0+0}"
  if [ "${w:-0}" -le 1 ]; then echo "no dropdown in the capture" >&2; return 1; fi
  # A dropdown that reaches the capture's edge is cut off.
  if [ $((y + h + bar)) -ge $((SHOT_HEIGHT * SCALE)) ] || [ "$((x + w))" -ge "$width" ]; then
    echo "the dropdown does not fit the ${BAR_WIDTH}x${SHOT_HEIGHT} capture (box $box)" >&2; return 1
  fi
  if [ "$3" = panel ]; then
    local left=$((x > pad ? x - pad : 0)) top=$((bar + (y > pad ? y - pad : 0)))
    magick "$1" -crop "$((x + w + pad - left))x$((y + h + pad + bar - top))+${left}+${top}" +repage -strip -define png:compression-level=9 "$2"
  else
    magick "$1" -crop "${width}x$((bar + y + h))+0+0" +repage -strip -define png:compression-level=9 "$2"
  fi
}

# Runs the bar's test process as nobody in particular: a user namespace in which the machine's name,
# the passwd entry (the power menu shows the user's full name) and the uptime are the fixtures'
# (tools/docs/shots/fixtures), so a picture holds nothing of the machine or the person taking it.
anonymous() {
  # exec: the shot's process is unshare itself, which becomes lunebar, so stopping it stops the bar.
  # shellcheck disable=SC2016 # the script is sh's, which expands $1 and $@
  exec unshare --map-root-user --mount --uts sh -c '
    hostname demo-desktop
    mount --bind "$1/passwd" /etc/passwd
    mount --bind "$1/uptime" /proc/uptime
    shift
    exec "$@"' sh "$root/tools/docs/shots/fixtures" "$@"
}

# Every step that matters stops the shot: this runs as `shoot ... || ...`, where set -e is off.
shoot() { # name scheme
  local name=$1 scheme=$2 cfg="$work/$2" ready="$work/$1-$2.ready" done="$work/$1-$2.done" mode width
  local target="docs/shots/$name-$scheme.png"
  rm -f "$target" # a failed shot leaves no picture, not an old one
  mkdir -p "$cfg/gtk-4.0" "$cfg/lunebar" "$cfg/home" || return 1
  printf '[Settings]\ngtk-interface-color-scheme=%s\ngtk-icon-theme-name=Adwaita\n' "$scheme" >"$cfg/gtk-4.0/settings.ini" || return 1
  swaymsg output '*' bg "${BACKGROUND[$scheme]}" solid_color >/dev/null || return 1
  swaymsg output '*' scale "$SCALE" >/dev/null || return 1
  TZ=UTC LANG=C.UTF-8 GDK_DEBUG=no-portals XDG_CONFIG_HOME="$cfg" HOME="$cfg/home" USER=demo LOGNAME=demo \
    LUNEBAR_SHOT="$root/tools/docs/shots/examples/$name.js" LUNEBAR_SHOT_CONFIG="$cfg/lunebar" \
    LUNEBAR_SHOT_READY="$ready" LUNEBAR_SHOT_DONE="$done" \
    anonymous "$root/target/debug/lunebar" --test tools/docs/shots/render.js >"$work/$name.log" 2>&1 &
  pid=$!
  for _ in $(seq 100); do [ -s "$ready" ] && break; kill -0 "$pid" 2>/dev/null || break; sleep 0.1; done
  if [ ! -s "$ready" ]; then
    tail -5 "$work/$name.log"; echo "$name: never ready" >&2; stop_bar; return 1
  fi
  mode=$(cat "$ready") # render.js's reading of the example's "// shot:" line
  width=$(output_width) || { stop_bar; return 1; }
  grim -g "$(((width - BAR_WIDTH) / 2)),0 ${BAR_WIDTH}x${SHOT_HEIGHT}" "$work/$name-$scheme.png" || { stop_bar; return 1; }
  : >"$done"
  wait "$pid" || true
  pid=
  crop_to_content "$work/$name-$scheme.png" "$target" "$mode"
}

stop_bar() {
  kill "$pid" 2>/dev/null || true
  wait "$pid" 2>/dev/null || true
  pid=
}

failed=()
for name in "${names[@]}"; do
  if [ ! -f "tools/docs/shots/examples/$name.js" ]; then
    echo "$name: no such example in tools/docs/shots/examples" >&2; failed+=("$name"); continue
  fi
  if head -1 "tools/docs/shots/examples/$name.js" | grep -q '^// shot: none'; then
    echo "$name: '// shot: none', nothing to photograph" >&2; continue
  fi
  ok=1
  for scheme in light dark; do shoot "$name" "$scheme" || ok=0; done
  [ $ok -eq 1 ] || failed+=("$name")
done
echo "shots: $((${#names[@]} - ${#failed[@]})) of ${#names[@]} example(s) in docs/shots"
if [ ${#failed[@]} -gt 0 ]; then echo "failed: ${failed[*]}" >&2; exit 1; fi
