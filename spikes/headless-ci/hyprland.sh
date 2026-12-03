#!/bin/bash
# Start Hyprland on the DRM backend (no parent compositor), check hyprctl, a headless output,
# layer-shell and screencopy, and save a screenshot to $1/hyprland.png.
# Aquamarine needs a libseat session and a KMS device. On a GPU-less Ubuntu runner (spike #7):
#   sudo modprobe vkms && sudo chmod 666 /dev/dri/*
#   sudo apt-get install hyprland seatd grim jq wayland-utils libgl1-mesa-dri
#   sudo seatd -u "$(id -un)" &
#   LIBSEAT_BACKEND=seatd spikes/headless-ci/hyprland.sh /tmp/out
set -u
S=$(cd "$(dirname "$0")" && pwd)
out=$1
mkdir -p "$out" "$XDG_RUNTIME_DIR/hypr"
unset WAYLAND_DISPLAY DISPLAY HYPRLAND_INSTANCE_SIGNATURE
before=$(ls "$XDG_RUNTIME_DIR/hypr")
Hyprland -c "$S/hyprland.conf" >"$out/hyprland.log" 2>&1 &
HP=$!
for _ in $(seq 100); do
  sleep 0.2
  sig=$(comm -13 <(echo "$before") <(ls "$XDG_RUNTIME_DIR/hypr") | head -1)
  [ -n "$sig" ] && [ -S "$XDG_RUNTIME_DIR/hypr/$sig/.socket.sock" ] && break
  kill -0 "$HP" 2>/dev/null || break
done
if ! kill -0 "$HP" 2>/dev/null; then
  echo "Hyprland exited"
  grep -E 'what\(\)|CRIT|ERR' "$out/hyprland.log" | head -5
  exit 1
fi
export HYPRLAND_INSTANCE_SIGNATURE=$sig
sleep 1
rc=0
hyprctl version | head -1
hyprctl monitors -j | jq -c '[.[] | {name, width, height}]' || rc=1
hyprctl output create headless
sleep 0.5
hyprctl monitors -j | jq -c '[.[] | {name, width, height}]' || rc=1
grep -iE 'GL_RENDERER|renderer|vkms|drm: ' "$out/hyprland.log" | head -8
sock=$(hyprctl instances -j | jq -r --arg s "$sig" '.[] | select(.instance == $s) | .wl_socket')
WAYLAND_DISPLAY=$sock wayland-info | grep -oE "'(zwlr_layer_shell_v1|zwlr_screencopy_manager_v1)'" | sort -u
for o in $(hyprctl monitors -j | jq -r '.[].name'); do
  if WAYLAND_DISPLAY=$sock timeout 10 grim -o "$o" "$out/hyprland-$o.png"; then echo "grim $o ok"; else echo "grim $o failed"; rc=1; fi
done
kill "$HP"
wait "$HP" 2>/dev/null
exit $rc
