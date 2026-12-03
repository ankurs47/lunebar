#!/bin/bash
# Run inside headless Sway (tools/bench/run.sh): start Niri nested (winit backend), check its IPC,
# layer-shell and screencopy, and save a screenshot to $1/niri.png.
# Example: WLR_RENDERER=pixman tools/bench/run.sh spikes/headless-ci/niri.sh /tmp/out
# On an Ubuntu 26.04 runner, Niri comes from ppa:duxlabs/dux-repo; apt there reads only amd64v3
# indexes, so download niri and xwayland-satellite from the PPA's binary-amd64 index and install
# the .debs together with libwayland-egl1 (Niri dlopens it without depending on it).
set -u
S=$(cd "$(dirname "$0")" && pwd)
out=$1
mkdir -p "$out"
export LIBGL_ALWAYS_SOFTWARE=1
sockets() { find "$XDG_RUNTIME_DIR" -maxdepth 1 -regex '.*/wayland-[0-9]+' -printf '%f\n' | sort; }
before=$(sockets)
niri -c "$S/niri.kdl" >"$out/niri.log" 2>&1 &
NP=$!
for _ in $(seq 50); do
  sleep 0.2
  sock=$(comm -13 <(echo "$before") <(sockets) | head -1)
  [ -n "$sock" ] && break
done
[ -z "$sock" ] && { echo "niri failed"; tail -5 "$out/niri.log"; exit 1; }
sleep 1
NIRI_SOCKET=$(find "$XDG_RUNTIME_DIR" -maxdepth 1 -name "niri.$sock.$NP.sock" | head -1)
export NIRI_SOCKET
rc=0
niri msg version || rc=1
niri msg --json outputs | jq -c '[.[] | {name, mode: .modes[.current_mode]}]' || rc=1
WAYLAND_DISPLAY=$sock wayland-info | grep -oE "'(zwlr_layer_shell_v1|zwlr_screencopy_manager_v1)'" | sort -u
WAYLAND_DISPLAY=$sock grim "$out/niri.png" && echo "grim ok" || rc=1
kill "$NP"
wait "$NP" 2>/dev/null
exit $rc
