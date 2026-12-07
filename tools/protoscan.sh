#!/bin/bash
# usage: protoscan.sh <dir>
# Which Wayland protocols each bar binds, by searching its source with rg. <dir> holds a checkout
# of each project below, named as listed (a `+` joins several checkouts into one column).
cd "$1" || exit 1
declare -A P=(
 [layer-shell]='zwlr_layer_shell|wlr-layer-shell|gtk_layer_|GtkLayerShell|Gtk4LayerShell|LayerShell\.|layershell|WlrLayershell'
 [ext-workspace]='ext_workspace|ext-workspace'
 [wlr-foreign-toplevel]='zwlr_foreign_toplevel|wlr-foreign-toplevel|wlr_foreign_toplevel'
 [ext-foreign-toplevel-list]='ext_foreign_toplevel_list|ext-foreign-toplevel-list'
 [session-lock]='ext_session_lock|ext-session-lock|SessionLock|session_lock'
 [idle-inhibit]='zwp_idle_inhibit|idle-inhibit-unstable|idle_inhibit'
 [idle-notify]='ext_idle_notif|ext-idle-notify'
 [screencopy]='zwlr_screencopy|wlr-screencopy|ext_image_copy_capture|ext-image-copy-capture|ScreencopyView'
 [toplevel-capture]='hyprland_toplevel_export|ext_image_capture_source|toplevel-export|ext-image-capture-source'
 [data-control]='zwlr_data_control|wlr-data-control|ext_data_control|ext-data-control'
 [output-mgmt]='zwlr_output_manag|wlr-output-management'
 [gamma-control]='zwlr_gamma_control|gamma-control'
 [cursor-shape]='wp_cursor_shape|cursor-shape'
 [hypr-focus-grab]='hyprland_focus_grab|focus-grab|HyprlandFocusGrab'
 [hypr-global-shortcuts]='hyprland_global_shortcut|global-shortcuts|GlobalShortcut'
 [virtual-kbd/IM]='zwp_virtual_keyboard|virtual-keyboard-unstable|zwp_input_method|input-method-unstable'
 [blur/bg-effect]='ext_background_effect|org_kde_kwin_blur|background-effect'
 [river-status]='zriver_status|river-status'
 [dwl-ipc]='zdwl_ipc|dwl-ipc'
 [xdg-activation]='xdg_activation|xdg-activation'
)
projects=(Waybar ironbar ashell wayle+wayle-services nwg-panel sfwbar quickshell astal+ags eww fabric ignis)
printf '%-26s' protocol; for p in "${projects[@]}"; do printf '%-11s' "${p%%+*}"; done; echo
for k in layer-shell ext-workspace wlr-foreign-toplevel ext-foreign-toplevel-list session-lock idle-inhibit idle-notify screencopy toplevel-capture data-control output-mgmt gamma-control cursor-shape hypr-focus-grab hypr-global-shortcuts virtual-kbd/IM blur/bg-effect river-status dwl-ipc xdg-activation; do
 printf '%-26s' "$k"
 for p in "${projects[@]}"; do IFS=+ read -ra dirs <<< "$p"; c=$(rg -il --no-messages -g '!*.md' -g '!*.lock' -g '!**/docs/**' -g '!**/website/**' -g '!CHANGELOG*' -e "${P[$k]}" "${dirs[@]}" | wc -l); if [ "$c" -gt 0 ]; then printf '%-11s' "Y($c)"; else printf '%-11s' '.'; fi; done; echo
done
