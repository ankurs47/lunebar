#!/usr/bin/env bash
# Drive the spike in a nested compositor: drive.sh <wayland-display> <step>...
# Steps: click:X,Y (absolute, layout coords)  type:TEXT  key:NAME  shot:FILE  wait:MS
set -euo pipefail
export WAYLAND_DISPLAY=$1; shift
for step in "$@"; do
  arg=${step#*:}
  case $step in
    click:*) wlrctl pointer move -20000 -20000; wlrctl pointer move "${arg%,*}" "${arg#*,}"; wlrctl pointer click left ;;
    move:*) wlrctl pointer move -20000 -20000; wlrctl pointer move "${arg%,*}" "${arg#*,}" ;;
    type:*) wtype "$arg" ;;
    key:*) wtype -k "$arg" ;;
    shot:*) grim "$arg" ;;
    wait:*) timeout "$(awk "BEGIN{print $arg/1000}")" tail -f /dev/null || true ;;
  esac
done
