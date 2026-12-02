#!/bin/bash
S=$(dirname "$0")
export WLR_BACKENDS=headless WLR_LIBINPUT_NO_DEVICES=1
unset DISPLAY
before=$(ls $XDG_RUNTIME_DIR | rg '^wayland-\d+$')
env -u WAYLAND_DISPLAY -u SWAYSOCK sway -c $S/sway.conf >$S/sway.log 2>&1 &
SP=$!
for i in $(seq 50); do sleep 0.2; new=$(comm -13 <(echo "$before" | sort) <(ls $XDG_RUNTIME_DIR | rg '^wayland-\d+$' | sort) | head -1); [ -n "$new" ] && break; done
[ -z "$new" ] && { echo "sway failed"; tail -5 $S/sway.log; kill $SP; exit 1; }
export WAYLAND_DISPLAY=$new XDG_CURRENT_DESKTOP=sway SWAYSOCK=$(ls $XDG_RUNTIME_DIR/sway-ipc.*.$SP.sock 2>/dev/null | head -1)
echo "headless sway on $new"
"$@"
kill $SP; wait $SP 2>/dev/null
