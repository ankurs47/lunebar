# Capabilities (R11)

Each compositor backend (Hyprland, Niri, Sway, generic) reports which features its compositor
offers. Widgets, dropdowns and config code check these capabilities, never the compositor's name,
so a new compositor needs only a backend and no widget changes. Config code sees them as `bar.caps`;
`svc.compositor` methods and fields are gated by them ([services.md](services.md#svccompositor-the-compositor-backend-r11-30-34-54-57)).
Settled in #14.

## Decisions

- **Static.** Capabilities are fixed once the backend has started: Wayland globals are probed from
  the first registry round trip, compositor IPC from its handshake (and version, where a feature is
  newer than the minimum supported release). Both finish before the config runs, so `bar.caps` is
  complete when `init.js` reads it. A global announced later is ignored until the next restart: no
  compositor in scope adds bar-relevant globals at runtime, and a compositor restart ends the
  Wayland connection, and so the bar, anyway. Reading a capability never subscribes to anything.
- **Booleans named after the feature, not the protocol**, `snake_case`: `windows`, not
  `foreign_toplevel`. A capability means "this backend can provide the feature", not "it is in use
  right now": whether the current workspace scrolls is data (`window.column` is `NaN`), not a
  capability.
- **Capabilities gate features a widget shows or hides as a whole, and method groups.** A single
  field the backend can't fill (`window.workspace` on the generic backend, an unnamed workspace) is
  `null` or `NaN` as usual and has no capability of its own.
- **Unknown names are errors.** `bar.caps` is frozen, and reading a name that doesn't exist throws
  with a suggestion (`bar.caps.window: unknown capability; did you mean windows?`), as unknown config
  keys do. The generated `.d.ts` lists every name.
- **Not capabilities:** layer-shell (required; without it the bar exits with an error), outputs
  (always from GDK), popover dropdowns (verified on every compositor in spike #5), focus grabs (not
  used). `workspace_per_output` is dropped: a workspace's `output` says where it lives.
- **Logged once.** At startup the bar logs the backend and the missing capabilities in one line,
  and each built-in widget hidden for a missing capability once. No repeated errors.

## The set

Yes/no per backend, with the source of each. "IPC" is the compositor's own socket; the generic
backend uses only Wayland protocols, and the IPC backends use protocols too where IPC lacks a
feature (blur, window capture). Protocol support is from `docs/research/protocols/`.

| Capability | Means | Hyprland | Niri | Sway | Generic |
| --- | --- | --- | --- | --- | --- |
| `workspaces` | `svc.compositor.workspaces`, `focus_workspace()` | IPC | IPC | IPC | ext-workspace-v1 |
| `windows` | `windows`, `focused_window`, `window.focus()`, `window.close()` | IPC | IPC | IPC | wlr-foreign-toplevel (no `window.workspace`) |
| `move_windows` | `window.move_to(workspace_id)` | IPC | IPC | IPC | no |
| `urgent` | Windows and workspaces report `urgent` | IPC | IPC | IPC | no (ext-workspace's urgent state only fills `workspace.urgent`) |
| `fullscreen` | Windows report `fullscreen` and its output, so `hide_on_fullscreen` works | IPC | no (the IPC reports no fullscreen state; #52) | IPC | wlr-foreign-toplevel |
| `columns` | Windows report `column` in a scrolling layout | IPC (scrolling layout) | IPC | no | no |
| `keyboard_layout` | `keyboard_layout`, `keyboard_layouts`, switching | IPC | IPC | IPC | no |
| `modes` | `mode`: Sway binding mode, Hyprland submap | IPC | no | IPC | no |
| `overview` | `overview`, `toggle_overview()` | no | IPC | no | no |
| `power_off_monitors` | `power_off_monitors()` (any input turns them on) | IPC | IPC | IPC | wlr-output-power-management, if present |
| `quit` | `quit()`: ends the session | IPC | IPC | IPC | no |
| `blur` | The bar can ask for blur behind its surface | ext-background-effect-v1 | ext-background-effect-v1 | no | ext-background-effect-v1, if present |
| `popup_keys` | An open dropdown receives keys (Escape, Tab, arrows) | yes | no | no | no |
| `window_capture` | Per-window capture is possible. No v1 consumer: kept so thumbnails can come later | ext-image-copy-capture | no | ext-image-copy-capture | ext-image-copy-capture + toplevel source, if present |

ext-workspace has no focus, so on the generic backend the focused workspace is the active one on
the focused window's output, or, with no focused window, the only active workspace if there is
just one. Workspaces the compositor marks hidden are left out, and a window's `id` is Lunebar's
own (foreign-toplevel has none).

The Niri backend needs Niri 25.05 or later (the first with the overview's event), and an older one
times out at startup and falls back to generic. It reads Niri's event stream on one connection of
`$NIRI_SOCKET`; the bar starts
once its whole first snapshot (workspaces, windows, keyboard layouts, overview) has arrived. Each
command opens a connection of its own, as `niri msg` does, and logs Niri's refusal. A window's
`output` is its workspace's, `column` is its column in the scrolling layout (`NaN` when floating),
and `move_to` brings a window without following it. Niri's IPC exposes no fullscreen state, so
`fullscreen` is false there until #52 finds another source.

A window's `urgent`, `fullscreen` and `column` are neutral without their capability, so
`LUNEBAR_CAPS=-urgent` hides them like a backend without it. `workspace.urgent` stays, since the
generic backend fills it without `caps.urgent`.

`popup_keys` is measured, not probed: it records what spike #5 found per compositor
([dropdowns.md](dropdowns.md#keyboard)), and #70 may change it. The generic backend assumes `false`.

In CI the generic backend runs on headless Sway, which covers `workspaces`, `windows`,
`fullscreen`, `power_off_monitors` and `window_capture` there, and the missing-capability paths for
the rest.

## Fallbacks

What built-in widgets ([builtins.md](builtins.md)) and features do when a capability is missing.

| Feature | Needs | Uses if present | Without it |
| --- | --- | --- | --- |
| `w.workspaces` | `workspaces` | `windows` (app icons per workspace and `.empty`, where `window.workspace` is known), `urgent` | Hidden. Without `windows`: numbers or names only; without `urgent`: no `.urgent` class |
| `w.focused_window` | `windows` | | Hidden |
| `w.taskbar` and its app menu | `windows` | `move_windows` ("bring here"), `urgent` | Hidden. Without `move_windows` the menu has no "bring here" |
| `w.urgent` | `windows`, `urgent` | | Hidden |
| `w.keyboard_layout` | `keyboard_layout` | | Hidden |
| `w.mode` | `modes` | | Hidden (it also hides in the default mode) |
| Column dots (example, #56) | `columns` | `overview` (a click opens it) | Hidden |
| Overview button (example) | `overview` | | Hidden |
| Power menu (example) | | `power_off_monitors`, `quit` | Those entries are left out; logind actions remain |
| `hide_on_fullscreen` | `fullscreen` | | The bar stays shown; logged once at startup |
| `blur` bar option | `blur` | | No blur; the bar lacks the `.blur` class, so CSS can use a more opaque background |
| Dropdown key hints | `popup_keys` | | Not shown |

Built-in widgets declare these in their definition (`needs: ['keyboard_layout']`), and the widget
reference lists them. A widget whose needs are missing builds nothing, so a `w.group` around it
hides when empty, and `lunebar check` lists what is hidden on the compositor it runs under.

Custom widgets test `bar.caps` directly. Since capabilities never change, a plain condition is
enough; no signal or `w.show` is needed, and children skip `null`:

```js
const overview = bar.caps.overview
    ? w.button(w.icon(bar.icon.overview), { on_click: () => svc.compositor.toggle_overview() })
    : null;
```

Calling a method whose capability is missing throws an error naming it (`compositor:
toggle_overview needs caps.overview`); fields that need a missing capability stay neutral (empty
lists, `null`, `false`).

## Blur

GTK doesn't bind ext-background-effect-v1, so the bar sets it on its layer surface through
`wayland-client` on GDK's connection, like the generic backend's protocols, with the bar's whole
surface as the region. The bar option `blur` (default `false`) asks for it; where `caps.blur` holds,
the bar window gets the `.blur` class, so a theme can be translucent with blur and more opaque
without. Hyprland users can still blur through their own `layerrule` on the `lunebar` namespace;
dropdowns aren't blurred in v1.

## Testing the fallbacks

Two environment variables let the author see the degraded paths on their own compositor:

- `LUNEBAR_BACKEND=generic` uses the generic backend whatever the compositor (as CI does on Sway).
- `LUNEBAR_CAPS=-blur,-windows` turns capabilities off. It can only remove: a capability the backend
  lacks can't be forced on.
