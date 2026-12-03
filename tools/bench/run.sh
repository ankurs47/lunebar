#!/bin/bash
S=$(dirname "$0")
export WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1
unset DISPLAY
sockets() { find "$XDG_RUNTIME_DIR" -maxdepth 1 -regex '.*/wayland-[0-9]+' -printf '%f\n' | sort; }
before=$(sockets)
env -u WAYLAND_DISPLAY -u SWAYSOCK sway -c "$S/sway.conf" >"$S/sway.log" 2>&1 &
SP=$!
for _ in $(seq 50); do sleep 0.2; new=$(comm -13 <(echo "$before") <(sockets) | head -1); [ -n "$new" ] && break; done
[ -z "$new" ] && { echo "sway failed"; tail -5 "$S/sway.log"; kill "$SP"; exit 1; }
SWAYSOCK=$(find "$XDG_RUNTIME_DIR" -maxdepth 1 -name "sway-ipc.*.$SP.sock" | head -1)
export WAYLAND_DISPLAY=$new XDG_CURRENT_DESKTOP=sway SWAYSOCK
echo "headless sway on $new"
rc=0
"$@" || rc=$?
kill "$SP"; wait "$SP" 2>/dev/null
exit "$rc"
