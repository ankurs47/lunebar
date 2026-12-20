#!/bin/bash
S=$(dirname "$0")
: "${XDG_RUNTIME_DIR:?must be set: Sway puts its sockets there}"
export WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1
# No GPU on CI runners: GTK's walk from Vulkan through GL to software took seconds per process and
# logged Mesa errors, so every process here, widget tests included, draws with cairo. Nor is there
# an accessibility bus, which GTK warns about.
export GSK_RENDERER=cairo GTK_A11Y=none
# Tells the test entry points (testing::require_headless_display) this display is not a live one.
export LUNEBAR_HEADLESS=1
# The host session's compositor variables would pick its backend (#30); inside, only Sway's count.
unset DISPLAY NIRI_SOCKET HYPRLAND_INSTANCE_SIGNATURE
sockets() { find "$XDG_RUNTIME_DIR" -maxdepth 1 -regex '.*/wayland-[0-9]+' -printf '%f\n' | sort; }
before=$(sockets)
env -u WAYLAND_DISPLAY -u SWAYSOCK sway -c "$S/sway.conf" >"$S/sway.log" 2>&1 &
SP=$!
for _ in $(seq 200); do new=$(comm -13 <(echo "$before") <(sockets) | head -1); [ -n "$new" ] && break; sleep 0.05; done
[ -z "$new" ] && { echo "sway failed"; tail -5 "$S/sway.log"; kill "$SP"; exit 1; }
# The Wayland socket comes before Sway answers IPC: wait for its IPC socket and a reply, so the
# command never races Sway's startup (on CI runners swaymsg got no reply in the first seconds).
ready=
for _ in $(seq 200); do
  SWAYSOCK=$(find "$XDG_RUNTIME_DIR" -maxdepth 1 -name "sway-ipc.*.$SP.sock" | head -1)
  if [ -n "$SWAYSOCK" ] && SWAYSOCK=$SWAYSOCK swaymsg -t get_version >/dev/null 2>&1; then ready=1; break; fi
  sleep 0.05
done
[ -z "$ready" ] && { echo "sway IPC not ready"; tail -5 "$S/sway.log"; kill "$SP"; exit 1; }
export WAYLAND_DISPLAY=$new XDG_CURRENT_DESKTOP=sway SWAYSOCK
echo "headless sway on $new"
rc=0
"$@" || rc=$?
kill "$SP"; wait "$SP" 2>/dev/null
exit "$rc"
