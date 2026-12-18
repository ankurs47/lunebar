# Capabilities (R11)

Each compositor backend reports which features its compositor offers. Widgets, dropdowns and
config code check these, never the compositor's name, so a new compositor needs only a backend.
Config code sees them as `bar.caps`.

## Decisions

- **Static:** fixed once the backend has started (Wayland globals from the first registry round
  trip, IPC from its handshake and version), before the config runs. Reading one subscribes to
  nothing.
- **Booleans named after the feature,** not the protocol: `windows`, not `foreign_toplevel`. A
  capability means "can provide", not "in use now".
- **Gate whole features and method groups.** A single field a backend can't fill is `null`.
- **Unknown names throw** with a suggestion; `bar.caps` is frozen.
- **Not capabilities:** layer-shell (required), outputs (from GDK), popover dropdowns (work
  everywhere).
- **Logged once** at startup: the backend and what it lacks.

## The set

| Capability | Means | Hyprland | Niri | Sway | Generic |
| --- | --- | --- | --- | --- | --- |
| `workspaces` | Workspaces, `focus_workspace()` | IPC | IPC | IPC | ext-workspace-v1 |
| `windows` | Windows, focus, close | IPC | IPC | IPC | wlr-foreign-toplevel and a seat |
| `window_workspaces` | `workspace` on windows | IPC | IPC | IPC | no |
| `move_windows` | `window.move_to()` | IPC | IPC | IPC | no |
| `urgent` | `urgent` on windows | IPC | IPC | IPC | no |
| `fullscreen` | `fullscreen` on windows; `hide_on_fullscreen` | IPC (not maximized) | no | IPC | foreign-toplevel |
| `columns` | `column` in scrolling layouts | no | IPC | no | no |
| `keyboard_layout` | Layouts and switching | IPC | IPC | IPC | no |
| `modes` | Binding mode or submap | IPC | no | IPC | no |
| `overview` | `overview`, `toggle_overview()` | no | IPC | no | no |
| `power_off_monitors` | `power_off_monitors()` | IPC | IPC | IPC | no |
| `quit` | End the session | IPC | IPC | IPC | no |
| `blur` | Blur behind the bar | ext-background-effect-v1 | ext-background-effect-v1 | no | if present |
| `popup_keys` | A dropdown receives keys | yes | no | no | no |
| `entry_keys` | A `w.entry` in a dropdown receives keys, and focus returns to the app on close | yes | yes | no | no |
| `window_capture` | Per-window capture; no v1 consumer | ext-image-copy-capture | if present | ext-image-copy-capture | if present |
| `stay_awake` | `svc.power.stay_awake` | idle-inhibit-unstable-v1 | idle-inhibit-unstable-v1 | idle-inhibit-unstable-v1 | if present |

### Backend notes

- **Generic:** ext-workspace has no focus, so the focused workspace is the active one on the
  focused window's output. Hidden workspaces are left out; window ids are Lunebar's own.
  It runs the commands the protocols have: `focus_workspace` (ext-workspace `activate` and
  `commit`), `window.focus()` (foreign-toplevel `activate` on the first seat) and `window.close()`.
  The rest need IPC, and the capabilities that are only those commands (`power_off_monitors`,
  `move_windows`, `quit`) aren't reported, so a widget that checks `bar.caps` never throws.
- **Hyprland:** the event stream says what changed; titles, focus, urgency, closing and submaps
  apply in place, anything else fetches a new snapshot (`j/monitors`, `j/workspaces`, `j/clients`,
  `j/devices`, `j/activewindow`, `j/submap`), one at a time and once more if events came during
  it. Commands use the running config's dispatch syntax (Lua or hyprlang, from `j/status`).
  Urgency comes from events only and lasts until the window is focused. Keyboard layouts are named
  as configured (`us`, `de`): Hyprland names only the active one in full. Its IPC has no
  scrolling-layout columns; `move_to` doesn't follow the window. Checked on 0.57.2.
- **Niri:** needs 25.05 or later (older times out and falls back to generic). One event-stream
  connection; each command opens its own. A window's `output` is its workspace's; `move_to` doesn't
  follow the window.
- **Sway:** its own i3 IPC client over GIO on `$SWAYSOCK` (sway-ipc(7)), no IPC crate. One
  connection subscribes to `workspace`, `window`, `mode`, `input` and `output` events; mode and
  title changes apply in place, anything else fetches a new snapshot (`GET_WORKSPACES`,
  `GET_TREE`, `GET_INPUTS`, `GET_BINDING_STATE`) the way Hyprland's does. A snapshot's requests
  share one connection and each command opens its own: Sway's small listen backlog refused
  connections opened at once while it was busy (EAGAIN under CI's hotplug churn). Ids are Sway's con ids; windows are tree nodes with a `pid`, the
  scratchpad's left out, Xwayland ones known by their class. Keyboard layouts are the first
  keyboard's, by Sway's names (`English (US)`); switching applies to every keyboard. Commands name
  workspaces, and Sway keeps backslashes in a quoted name, so a name is quoted with the quote it
  doesn't contain (one with both can't be focused). `move_to` doesn't follow the window. Checked on
  1.12.
- `popup_keys` and `entry_keys` are measured per compositor, not probed. Without
  `entry_keys` the bar never leaves keyboard mode `none`.
- CI runs the Sway backend on headless Sway (workspaces and modes followed live), and the generic
  backend there through `LUNEBAR_BACKEND=generic`: `workspaces`, `windows`, `fullscreen`,
  `window_capture`, and the missing paths for the rest.

## Fallbacks

| Feature | Needs | Uses if present | Without it |
| --- | --- | --- | --- |
| `w.workspaces` | `workspaces` | `windows` and `window_workspaces` (app icons, `.empty`), `urgent` | Hidden; or numbers only / no `.urgent` |
| `w.focused_window` | `windows` | | Hidden |
| `w.taskbar` | `windows` | `move_windows` and `window_workspaces` ("bring here", `filter: 'workspace'`), `urgent` | Hidden; or no "bring here", and every window on the output |
| `w.urgent` | `windows`, `urgent` | | Hidden |
| `w.keyboard_layout` | `keyboard_layout` | | Hidden |
| `w.mode` | `modes` | | Hidden |
| `hide_on_fullscreen` | `fullscreen` | | Bar stays shown; logged once |
| `blur` option | `blur` | | No blur, no `.blur` class |
| Dropdown key hints | `popup_keys` | | Not shown |
| Wi-Fi password entry | `entry_keys` | | "Use the editor" |

Built-ins declare `needs`; a widget whose needs are missing builds nothing, so an enclosing
`w.group` hides. Custom widgets test `bar.caps` with a plain condition (it never changes):

```js
const overview = bar.caps.overview
    ? w.button(w.icon(bar.icon.overview), { on_click: () => svc.compositor.toggle_overview() })
    : null;
```

## Blur

GTK doesn't bind ext-background-effect-v1, so the bar sets it on its layer surface through
`wayland-client` on GDK's connection, covering the whole surface. Where it holds, the window gets
`.blur` so a theme can be more translucent. Dropdowns aren't blurred in v1.

## Testing the fallbacks

- `LUNEBAR_BACKEND=generic` forces the generic backend.
- `LUNEBAR_CAPS=-blur,-windows` removes capabilities (it can't add them).
