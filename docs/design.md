# Lunebar: design for a CSS-themed, Lua-scriptable Wayland bar

Dec 2, 2026 · @Ankur Srivastava · Draft for iteration

## Context and goals

Build a Wayland bar that combines a ready-made bar's standard widgets with a framework's freedom: CSS theming, rich dropdowns, and custom widgets whose code runs inside the bar. No existing project offers all of these. Ashell and Wayle have rich dropdowns but only subprocess-based custom modules and no CSS. Ironbar has CSS and popups but weak Niri support and script-driven data. Quickshell has everything except CSS and built-in standard widgets.

**Goals**

- A bar people install and configure, not a framework they program from scratch
- Standard widgets that work out of the box on Hyprland first, then Niri
- Custom widgets and data sources written in the config, running in-process
- Real CSS for styling, with hot reload

**Non-goals**

- Lock screen, idle management, notification daemon, polkit agent, launcher: separate programs
- X11 support
- Window thumbnails in v1. Deferred: they need capture protocols GTK doesn't bind, full-size buffers (about 14 MB per 2560×1440 window), and Niri has no window capture. The window\_capture capability stays in R11 so they can be added later without an API change.
- A visual settings app: configuration is files only (\`init.lua\` and CSS)

**Companion programs.** What the Quickshell config does today that Lunebar leaves to separate programs. Each works on Hyprland, Niri and Sway; matugen templates keep their colours in step with the bar.

| Feature | Program | Notes |
| --- | --- | --- |
| Lock screen | hyprlock (or swaylock, gtklock) | ext-session-lock |
| Idle dim, lock, screen-off | hypridle (or swayidle) | ext-idle-notify |
| Polkit prompt | hyprpolkitagent (or polkit-gnome) |  |
| Notifications: toasts and history | swaync (or mako) | Lunebar ships a bell widget for it (below) |
| Clipboard history with filter | cliphist + fuzzel | data-control |
| Launcher | fuzzel (or walker) |  |
| Volume and brightness OSD | swayosd | Bound to the media keys in the compositor config; the bar never invokes it |

Stays in Lunebar:

- **Notification bell:** a shipped Lua widget that reads swaync's state stream (`swaync-client --subscribe-waybar`: unread count, do-not-disturb) and opens swaync's panel on click.
- **Screenshot and power menus:** example Lua widgets that run `grim`/`slurp`, `niri msg` or `hyprctl` through `bar.process`.
- **Volume and brightness from the bar:** levels are set directly (libpulse, logind, ddcutil) with no OSD, since the widget already shows the level. Keyboard changes made through swayosd show up through service events: libpulse events for volume; udev change events for the backlight with a 1–2 s poll as fallback; DDC/CI polled only while the brightness dropdown is open, otherwise about every 30 s (each read takes about 0.3 s).

## Requirements

The hardest requirement is in-process custom widgets: the config must contain real code, so the bar needs an embedded scripting language.

| # | Requirement | What it means in practice | Priority |
| --- | --- | --- | --- |
| R1 | Rich CSS theming | Selectors, classes, states (`:hover`, `.alert`), transitions, palette variables, hot reload | Must |
| R2 | Rich dropdowns and popovers | Anchored panels with sliders, toggles, live lists; close on outside click. Text input and keyboard navigation come later (#70) | Must |
| R3 | Dynamic and graphic content | Sparklines, graphs, images (album art), progress bars, animations | Must |
| R4 | Custom widgets | Defined in the config: bar view and dropdown, composed from the same primitives as built-ins | Must |
| R5 | In-process polling and services | Timers, file watches, sockets, HTTP and D-Bus from config code, with no shell subprocess per tick | Must |
| R6 | Built-in standard widgets | Workspaces, focused window, taskbar, tray, clock and calendar, audio, network, Bluetooth, battery, power profile, media, system stats, brightness (laptop backlight via logind, external monitors via DDC/CI), stay awake (idle inhibit), quick settings panel | Must |
| R7 | Compositors | Hyprland at launch: it offers every protocol the design uses (focus grab, blur) and the richest IPC. Niri second, with the same popover dropdowns (verified in spike #5; see Dropdowns on Niri). Sway third (popover dropdowns), through i3 IPC (modes, keyboard layout, window tree); generic fallback through `ext-workspace` and `foreign-toplevel` | Must (Hyprland); Should (Niri); Should (Sway) |
| R8 | Multi-monitor | One bar per output, per-output layout overrides | Must |
| R9 | Footprint | Idle CPU under 1%; RAM in the range of other GPU-rendered bars (roughly 60–150 MB) | Should |
| R10 | Packaging | Fedora COPR first, then distro packages | Should |
| R11 | Graceful degradation per compositor | Each backend (Hyprland, Niri, Sway, generic) reports what its compositor supports: workspaces, window list, focus grab, window capture, blur, keyboard layout, modes. Widgets check these capabilities and fall back or hide a feature instead of failing: plain transparency without blur. Unknown compositors get the generic backend (ext-workspace, foreign-toplevel). Capabilities are visible to Lua as bar.caps, so custom widgets can degrade the same way. | Must |

## Options considered

**Decision: Rust + GTK4 + embedded Lua, as a standalone product. Lunebar is not built on Quickshell**. Licence: MIT, so code from MIT projects (wayle-services, Ironbar) can be reused, but not from GPL-3.0 Ashell. GTK4 is the only toolkit that meets R1 (real CSS) and R2 (native popovers) together.

| Option | CSS (R1) | Popovers (R2) | In-process user code (R5) | Effort | Verdict |
| --- | --- | --- | --- | --- | --- |
| Rust + GTK4 + Lua | Yes, GTK CSS | Native `GtkPopover` | Lua via `mlua` | 6–9 months to parity | **Chosen** |
| Build on Quickshell (QML) | No; theme tokens instead | First-class `PopupWindow` | QML/JS | Weeks; your config already has \~30 widgets | **Rejected: Lunebar is a standalone product, and Quickshell has no CSS** |
| C++ / Qt from scratch | No | Yes | QML/JS | Highest | Rebuilds Quickshell without CSS |
| Rust + Iced (like Ashell) | No | No native popovers | Would need Lua anyway | High | Fails R1, R2 |
| Web tech (Tauri/WebKitGTK) | Full web CSS | Yes | JavaScript | Medium | 150 MB+ RAM; awkward layer-shell and multi-monitor |
| Python + GTK4 (like Ignis) | Yes | Yes | Python | Medium | Fine personally; weaker as a long-running product |

GTK CSS isn't web CSS: there's no flexbox or grid. Layout lives in the config; looks live in CSS.

## Proposed architecture

One Rust process runs a GTK4 main loop with an embedded Lua runtime. Services and compositor backends run on tokio and publish reactive state that both built-in and custom widgets read.

```mermaid
---
title: Config code and built-in widgets share one runtime and one services layer
config:
  flowchart:
    wrappingWidth: 400
---
flowchart TB
  lua["<b>init.lua</b><br/><small>Your config: layout, module options, custom widgets<br/>A Lua table; hot-reloaded on save</small>"]
  css["<b>style.css + palette</b><br/><small>Classes and states: .alert, :hover<br/>@define-color palette from matugen</small>"]
  rt["<b>Lua runtime</b><br/><small>mlua, sandboxed<br/>Reactive state, poll, watch, timers<br/>HTTP, D-Bus, sockets, IPC handlers</small>"]
  svc["<b>Services</b><br/><small>Rust, tokio<br/>Audio, network, Bluetooth, power,<br/>media, tray, system stats</small>"]
  wd["<b>Widgets and dropdowns</b><br/><small>Built-in and custom, written in one API<br/>Anchored popovers on every compositor</small>"]
  cmp["<b>Compositor backends</b><br/><small>Hyprland IPC first; Niri, then Sway<br/>Generic: ext-workspace, toplevel list</small>"]
  gtk["<b>GTK4 windows</b><br/><small>gtk4-layer-shell: one bar per output, per-output layouts<br/>GSK GPU rendering; CSS provider reloads styles on save</small>"]

  lua --> rt
  svc -- "&nbsp;&nbsp;reactive state&nbsp;&nbsp;" --> rt
  rt --> wd
  cmp -- "&nbsp;&nbsp;workspaces, windows&nbsp;&nbsp;" --> wd
  wd --> gtk
  css --> gtk

  classDef main stroke-width:2px
  class rt main
```

The Lua runtime is the centre of the design. Built-in widgets go through it too, which keeps the API honest. Dropdowns are GTK popovers on every compositor, Niri included (spike #5).

**Lua and threading.** The runtime is Lua 5.4 through mlua. The Lua VM lives on the GTK main thread; services and compositor backends run on tokio worker threads and send updates to it over channels. Every Lua callback (poll, click, signal handler) runs as a coroutine. Async calls such as `bar.http.get` or a D-Bus call start the work on tokio and suspend the coroutine; the main loop keeps running, and the coroutine resumes with the result. User code reads sequentially, errors work with `pcall`, and I/O never blocks the bar. Async calls made outside a coroutine, such as at the top level of `init.lua` during config load, raise a clear error.

Spike #8 (`spikes/lua-async`, passing on Niri and headless Sway) settled the mechanics. Each callback gets its own Lua thread, which runs as a future on the GLib main context (`glib::spawn_future_local`). Async functions spawn their work on tokio and await the `JoinHandle`, so they always resume on the main thread. With 100 suspended callbacks the 10 ms UI timer never slipped by more than 0.3 ms; with 10,000 the worst gap was about 150 ms. Two mlua details shape the runtime:

- Hooks are per Lua thread in mlua 0.12: `Lua::set_hook` covers only the main thread, so every callback thread installs the instruction-count hook itself. The hook checks wall time per slice (one resume), so time spent suspended doesn't count; a runaway loop is stopped after the budget (200 ms in the spike) and the bar carries on.
- mlua doesn't report misuse clearly by itself. At config load an async call gives "attempt to yield from outside a coroutine". Inside the user's own `coroutine.wrap` it silently returns mlua's internal pending marker. Lunebar wraps every async function in a guard that checks the current thread is one it drives and raises "`bar.sleep` is async and can't run at config load / inside coroutine.wrap" instead.

LuaJIT was rejected because its debug hooks don't fire inside compiled loops, so runaway code can't be stopped; Luau's sandboxing isn't needed for a user's own config. Editor completion comes from LuaLS annotation files shipped with Lunebar.

**Hot reload and errors.** A reload never leaves the bar broken: the new config is built beside the old one and swapped in only if it loads cleanly. File events are debounced by about 150 ms, since editors save by writing a temp file and renaming it.

| Case | Behaviour |
| --- | --- |
| Lua error on reload (syntax, error at load, malformed return table) | Build the config in a fresh Lua VM while the old bar runs; swap only on success, otherwise discard it and keep the old bar |
| CSS error | Load into a new style provider first; on parse errors keep the old provider, otherwise swap |
| Broken config at startup | Start with a built-in default config (workspaces, clock, tray) instead of exiting |
| Runtime error in a callback | Logged, never fatal; the widget gets an `.error` class |

Errors show in a `.lunebar-error` widget on the bar whose dropdown gives the message with `file:line`; it clears on the next good reload, and can optionally send a desktop notification over D-Bus. Services are owned by Rust, so they keep running and nothing reconnects. Lua state (`bar.state`, poll results) starts fresh, polls re-run immediately, and open dropdowns close. Later: `bar.persist(key, init)` to keep chosen values across reloads.

**Dependencies.** Use focused crates, write thin zbus proxies where no good crate exists, and copy individual services from wayle-services (MIT, with attribution) rather than depending on it: it's young and its API will change. Check each crate's licence and recent activity before the first commit that uses it.

| Area | Crate or approach | Notes |
| --- | --- | --- |
| UI | `gtk4`, `gtk4-layer-shell` |  |
| Lua | `mlua` (lua54, async) |  |
| Tray (StatusNotifierItem + dbusmenu) | `system-tray` | Used by Ironbar |
| Audio | `libpulse-binding` via pipewire-pulse | As Ironbar, Ashell and Waybar do; native `pipewire-rs` needs WirePlumber metadata for default devices |
| Bluetooth | `bluer` | Official BlueZ crate |
| NetworkManager, UPower, power profiles, MPRIS | Own `zbus` proxies | Small D-Bus interfaces; wayle-services as reference |
| Niri IPC | `niri-ipc` | Published by Niri, versioned with it |
| Sway IPC | `swayipc-async` |  |
| Hyprland IPC | Own client | JSON over two sockets; the `hyprland` crate lags releases |
| Generic protocols (ext-workspace, foreign-toplevel) | `wayland-client`, `wayland-protocols` on GDK's connection |  |
| `.desktop` parsing | `freedesktop-desktop-entry` | Icon themes via GTK's IconTheme |
| Secrets (`bar.secret`) | `oo7` |  |
| Async, files, HTTP, time | `tokio`, `notify`, `reqwest` (rustls), `jiff` |  |

**Capabilities (R11).** Each compositor backend implements one trait and returns a capability set when it starts; Wayland protocol support is probed from the registry at the same time. Widgets and dropdowns read these capabilities rather than the compositor's name, so a new compositor only needs a backend, never changes to widgets. A missing capability is logged once at startup, never as a repeated error.

## Dropdowns on Niri

**Decision: GtkPopover (an xdg\_popup with a grab) is the dropdown on every compositor, Niri included.** Spike #5 verified popup grabs from a layer-shell bar on Niri 26.04 and Hyprland 0.57.2, so there is one dropdown code path. hyprland-focus-grab isn't needed: it only matters when a dropdown is a separate panel surface, not a popup. Layer-shell overlays are not built.

The Quickshell config uses overlays (popups/Popup.qml is a PanelWindow with exclusive keyboard focus) because Quickshell's PopupWindow doesn't grab. That was a Quickshell constraint, never a test of Niri.

| Approach | Dismiss on outside click | Keyboard input (filter boxes) | Size and position | Compositors |
| --- | --- | --- | --- | --- |
| GtkPopover (xdg\_popup + grab) | Core xdg-shell grab | Yes, the grab gives the popup keyboard focus | Anchored to the widget; the compositor flips or slides it to stay on the output | Hyprland and Niri (verified); any with layer-shell popups |
| Layer-shell overlay + click-catcher | A full-output transparent layer catches the click | Yes, with exclusive keyboard focus | Anywhere on the output | Any with layer-shell |
| Layer-shell panel + hyprland-focus-grab | Compositor-managed grab | Yes | Anywhere on the output | Hyprland only |

The overlay's known limits: a click on another monitor doesn't dismiss it, exclusive keyboard focus blocks typing in apps until it closes, and it adds a full-output surface per open dropdown.

**Spike results (#5, 2 Dec 2026).** A Rust gtk4-layer-shell bar with GtkPopovers holding an entry, a slider and a 40-row list (420×500, from a 30 px bar), run in nested Niri 26.04, Hyprland 0.57.2 and Sway 1.12 driven by wlrctl and wtype, then tried by hand on Niri 26.04. Code and scripts: `spikes/popover-grab`.

| Check | Hyprland 0.57.2 | Niri 26.04 | Sway 1.12 |
| --- | --- | --- | --- |
| Outside click closes it, same output | Yes | Yes | Yes |
| Outside click closes it, another output | Yes | Not tested: one monitor here | Yes |
| Entry gets keys, bar keyboard `none` | Yes | No: keys go to the focused window | No: keys reach neither the entry nor the app |
| Entry gets keys, bar keyboard `on-demand` | Yes | Yes | Yes |
| Entry gets keys, bar `none` switched to `on-demand` while open | Yes | Yes | No (switching to `exclusive` doesn't help either) |
| Focus returns to the app on close | With `none` or the switch; with plain `on-demand` it stays on the bar | Same as Hyprland | Only with `on-demand` dropped to `none` for 100 ms on close, and only after Escape: after an outside click, keys are lost and the next open closes at once |
| Stays on its output at the edges | Yes, top and bottom bars | Yes, top and bottom bars | Yes, top bar |
| Larger than the bar | Yes | Yes | Yes |
| Open animation | None built in; a 150 ms CSS fade on the contents is acceptable; close is instant | Same | Not checked |

**Decision: keyboard interactivity `none` everywhere, and no text entries in dropdowns for now.** The bar never takes keyboard focus, so dropdowns are click-only (sliders, toggles, lists, buttons all work with `none`). The only entry in the Quickshell config's dropdowns is the Wi-Fi password; until text entries land, new secured networks are joined with `nmtui` or `nm-applet`. Text entries are [#70](https://github.com/ankurs47/lunebar/issues/70): the table shows the way on Hyprland and Niri (switch to `on-demand` while a dropdown with an entry is open, back to `none` on close), and Sway is still unsolved.

The click that dismisses a popover isn't passed on, so clicking another bar button closes the open dropdown without opening the next, as in GTK apps.

## Config format

Decision: **Lua as the only config language**, with `init.lua` as the entry point, plus **CSS files** for styling. `init.lua` returns a table and can `require` any other Lua file in the config folder, so a config can be one file or many. Lua reads as declaratively as TOML for simple settings, and it holds custom widgets and per-monitor logic without a second language.

| Format | Simple settings | Nested widget trees | Logic and custom widgets | Verdict |
| --- | --- | --- | --- | --- |
| **Lua** | Good (table literals) | Good | Yes, in-process | **Chosen** |
| TOML | Excellent | Poor (`[[a.b.c]]` arrays) | No, needs a second language | Rejected; Ironbar ended up with TOML + Lua |
| KDL | Good (familiar from Niri) | Good | No | Rejected |
| YAML | Good | Good | No | Rejected: indentation pitfalls, `no` becomes false |
| JSON | Fair | Fair | No | Rejected: no comments |

Example `~/.config/lunebar/init.lua`:

```lua
local bar = require("bar")
local w, svc = bar.widgets, bar.services

-- A custom widget: polled in-process, with a rich dropdown.
-- The tree is built once; properties given as functions re-run when the signals they read change.
local notifs = bar.poll { every = "2m", init = {}, fn = function()
  local r = bar.http.get("https://api.github.com/notifications",
    { headers = { Authorization = "Bearer " .. bar.secret("gh_token") } })
  return bar.json.decode(r.body)
end }  -- a signal

local github = w.button {
  name  = "github", icon = "github",
  label = function() local n = #notifs:get(); return n > 0 and tostring(n) or nil end,
  class = function() return #notifs:get() > 0 and "alert" or nil end,
  dropdown = w.each { items = notifs, key = "id", row = function(n)  -- n: a signal for one item
    return w.row {
      w.label { text = n:map(function(x) return x.subject.title end) },
      w.label { text = n:map(function(x) return x.repository.name end), class = "muted" },
    }
  end },
}

return {
  bars = { {
    output = "*", position = "top", height = 32,
    left   = { w.workspaces {}, w.focused_window { max_chars = 50 } },
    center = { w.clock { format = "%a %d %b  %H:%M", dropdown = "calendar" } },
    right  = { github, w.tray {}, w.volume { scroll_step = 5, dropdown = "mixer" },
               w.network { dropdown = "wifi" }, w.battery {} },
  } },
  style = { "style.css", "~/.cache/matugen/colors.css" },  -- hot-reloaded
}
```

### Splitting the config into files

The config folder is on Lua's module path, so `require("widgets.github")` loads `widgets/github.lua`. Hot reload watches every file that was loaded, not just `init.lua`. CSS splits the same way with `@import`.

```
~/.config/lunebar/
├── init.lua            -- entry point: returns { bars = ..., style = ... }
├── bars.lua            -- layouts, per monitor
├── widgets/
│   ├── github.lua      -- one custom widget per file
│   └── home_assistant.lua
├── hosts/
│   └── laptop.lua      -- per-machine overrides
├── style.css           -- @import "colors.css"; @import "widgets.css";
└── widgets.css
```

```lua
-- init.lua
local bar  = require("bar")
local bars = require("bars")
local host = bar.try_require("hosts." .. bar.hostname())  -- nil if absent

return bar.merge({ bars = bars, style = { "style.css" } }, host)
```

```lua
-- widgets/github.lua
local w = require("bar").widgets
return w.button { name = "github", ... }
```

## Lua widget API (sketch)

Everything in the API is reactive, with fine-grained signals: the widget tree is built once, and a changed value updates only the properties that read it. Nothing is rebuilt or diffed, so focus, scroll position and typed text survive updates. Built-in widgets are written against the same API, so custom widgets can do anything a built-in can.

| Area | API (draft) | Notes |
| --- | --- | --- |
| Reactive state | `bar.state(init)`, `s:get/set/update/peek/map`, `bar.derive(fn)`, `bar.effect(fn)`, `bar.on_cleanup(fn)` | Fine-grained signals, as in Solid or Quickshell bindings. Any widget property may be a function; it re-runs only when the signals it read change. Details in [Reactivity](#reactivity) |
| Polling | `bar.poll { every = "5s", fn = ... }` | Runs on the main loop; errors are logged, never crash the bar |
| Streams | `bar.watch.file(path)`, `bar.socket(path)`, `bar.process { cmd = ... }` | Line or JSON streams; `process` exists but is never required |
| Network | `bar.http.get/post` (async) | Timeouts and rate limits by default |
| D-Bus | `bar.dbus.system/session:proxy(name, path, iface)` | Properties are reactive state; signals become events |
| Services | `svc.audio`, `svc.network`, `svc.bluetooth`, `svc.battery`, `svc.power`, `svc.media`, `svc.compositor`, `svc.system` | The same objects the built-in widgets use |
| Widgets | `w.row`, `w.label`, `w.icon`, `w.image`, `w.button`, `w.slider`, `w.graph`, `w.each`, `w.show` … | Each maps to one GTK widget and takes the common props (`class`, `id`, events). Full list in [Widget primitives](#widget-primitives) |
| Dropdowns | `dropdown = <widget>` on any widget, or `w.dropdown { anchor, content }` | Anchored, dismiss on outside click; click-only until text entries land (#70) |
| Actions | `on_click`, `on_scroll`, `on_right_click`; `bar.ipc.on(name, fn)` | IPC lets keybindings open dropdowns |
| Secrets | `bar.secret(name)` | Reads from the keyring or a file; never logged |

Syntax: plain Lua tables and functions, with no build step, so error line numbers point at the user's file and LuaLS type checking works. Signals have a `:map(fn)` method so most dynamic properties need no wrapper function: `w.label { text = player:map(function(p) return p.title end) }`. Fennel and JSX-style preprocessors were rejected (no LuaLS support, errors point at generated code); Fennel users can still `require("fennel")` from their own config.

### Reactivity

Signals hold values; computations read them and re-run when they change. A computation is a widget
property given as a function or signal, a `bar.derive`, or a `bar.effect`. Reading a signal with
`:get()` inside a computation subscribes it; nothing else does.

| API | What it does |
| --- | --- |
| `bar.state(init, opts)` | A writable signal. `opts.equals` replaces the equality check (below) |
| `s:get()` | Current value; subscribes the running computation |
| `s:peek()` | Current value without subscribing |
| `s:set(v)` | Sets the value now; dependents update in the next flush |
| `s:update(fn)` | `s:set(fn(s:peek()))` |
| `s:map(fn)` | Shorthand for `bar.derive(function() return fn(s:get()) end)` |
| `bar.derive(fn)` | A read-only signal computed from others, cached; notifies only when its result changes |
| `bar.effect(fn)` | Runs `fn` now and again whenever what it read changes. For side effects: a notification when the battery is low, a fetch when a selected city changes |
| `bar.on_cleanup(fn)` | Runs `fn` when the current owner (below) is disposed or the effect re-runs |

Service properties, D-Bus properties, `bar.poll` and the stream APIs all return read-only signals of
the same kind. Calling `:set` on them is an error.

**Sync and async.** Properties, `bar.derive` and `:map` run synchronously and must not suspend: an
async call inside one raises an error that points to `bar.effect` or `bar.poll`. A `bar.effect` runs
as a coroutine like every callback, so it may call `bar.http.get`. Only reads before its first
suspension are tracked (as in Solid). If a dependency changes while a run is suspended, that run is
cancelled, its cleanups run, and a fresh run starts, so a slow response never overwrites a newer
one.

**Batching and timing.** `set` changes the value at once (a following `get` sees it) and schedules
one flush on the GLib main loop at a priority just above GTK's redraw. Everything set in one
callback, or arriving together from services (the channel is drained first), lands in one flush and
one frame. No explicit `bar.batch` is needed. Within a flush, derived signals update before the
properties and effects that read them, so nothing sees a mix of old and new values. An effect that
keeps setting what it reads is stopped after 100 rounds with an error.

**Equality.** A `set` whose value equals the old one does nothing. The default check is Lua `==`:
values for strings, numbers and booleans, identity for tables. No deep comparison: it costs time
on every set and needs cycle handling. A new table with the same contents (a poll returning the same
JSON) still notifies, but derived values and `:map` results usually come out equal and stop the
update there. Rust services compare with `PartialEq` before sending, so unchanged service data never
reaches Lua. `opts.equals` takes a function, or `false` to notify on every set.

**Tables are replaced, not mutated.** Changing a table in place and setting it again does nothing,
because it's the same table. Lists are replaced whole (`s:update(function(l) ... return new end)`);
`w.each` matches rows by key, so a replaced list only builds rows whose key is new, and kept rows get
their changed item through their item signal. No list-update helpers in v1.

**Ownership and disposal.** Every computation belongs to the owner that was current when it was
created: the config root, a bar on an output, a `w.show`/`w.match` branch, a `w.each` row, or a
running effect. Disposing an owner disposes everything under it: subscriptions are dropped,
`bar.on_cleanup` handlers run, suspended coroutines are cancelled, and polls and timers created there
stop. Owners are disposed when a branch switches away, a row's key disappears, an output is
unplugged, or a config reload swaps in the new VM (the old root, and with it the old VM, goes).
Signals and polls at the top level of `init.lua` belong to the root and live until the next reload.
Disposal follows owners, not GTK widget lifetimes: a widget can be removed from its parent for a moment (a stack
page) without losing its bindings. Bindings hold GTK widgets by weak reference to avoid cycles.

**Errors.** A computation that raises an error is logged with `file:line` and shown in
`.lunebar-error`. A property keeps its last value, a derive its last result; other computations carry
on. Computations run under the same instruction-count budget as callbacks. Writing to a signal
from inside a property or derive is an error; that's what effects are for.

**Rust services.** Services keep their state on tokio and send changes over channels. On the main
thread each property is a signal in the same graph as Lua's (one per property, e.g.
`svc.audio.volume` and `svc.audio.muted`, not one per service), so a volume change doesn't wake a
widget that only reads `muted`. Values are converted to Lua on first read and cached per version, so
repeated reads return the same table and identity equality works. Lists (sinks, players, networks)
are signals of lists whose items carry a stable key for `w.each`. A service starts when one of its
signals is first read, so an unused service (Bluetooth on a desktop) never touches D-Bus. Once
started it keeps running across reloads. Actions are methods (`svc.audio:set_volume(v)`), async when
they wait for a reply.

### Widget primitives

Built-in and custom widgets are made from the same primitives. Each one is a single GTK widget, so
CSS selectors follow GTK's node names (`scale trough highlight`, `levelbar block`). The list comes
from what the reference Quickshell bar actually uses: labels, rows and columns, list repeaters,
sparklines, meters, grids, wrapping chip rows, scroll lists, expand-in-place detail panes and app
icons.

**Common props**, accepted by every primitive. Every prop, here and in the table below, except
`name`, `id`, `dropdown` and the `on_*` handlers may be a signal or a function that re-runs when
the signals it reads change.

| Prop | Meaning |
| --- | --- |
| `name` | Type class (`.github`), the dropdown's class, and the name `bar.ipc` uses to open its dropdown |
| `class`, `id` | Extra CSS classes (string or list) and the CSS id. State is expressed as classes |
| `visible` | Hides the widget but keeps it built (compare `w.show`) |
| `tooltip` | Text or Pango markup |
| `sensitive` | `false` greys it out and ignores input |
| `hexpand`, `vexpand`, `halign`, `valign` | GTK packing: `"start"`, `"center"`, `"end"`, `"fill"`. Sizes, margins and padding are CSS |
| `on_click`, `on_right_click`, `on_middle_click` | Click handlers, on any widget (a `GtkGestureClick`), not only buttons |
| `on_scroll(dir)` | `"up"`, `"down"`, `"left"`, `"right"`; touchpad scrolling is accumulated into steps |
| `on_hover(inside)` | Pointer enters or leaves |
| `dropdown` | A widget shown in a popover anchored here; see Dropdowns above |

Handlers run as coroutines, like every callback. A `w.label("text")` shorthand takes the text as the
only argument; containers take their children as the array part of the table.

| Primitive | GTK widget | Props | Events | When |
| --- | --- | --- | --- | --- |
| `w.row`, `w.column` | `GtkBox`. Container: children in a single line, horizontal (row) or vertical (column) | `spacing`, `homogeneous`, children | | v1 |
| `w.grid` | `GtkGrid`. Container: children in rows and columns | `columns`; children fill cells left to right; `span` on a child | | v1 |
| `w.flow` | `GtkFlowBox` (no selection). Container: children wrap onto new lines, like chips | `max_per_line`, `spacing`; children wrap | | v1 |
| `w.scroll` | `GtkScrolledWindow`. Container (one child): scrollbars once the child exceeds a size | `max_height`, `max_width`, `horizontal`; one child | | v1 |
| `w.overlay` | `GtkOverlay`. Container: children stacked on top of a base child, e.g. a badge on an icon | base child, then overlays with `halign`/`valign` (badges) | | v1 |
| `w.stack` | `GtkStack`. Container: named pages, one shown at a time, with a transition | `pages = { name = widget }`, `page` (signal of a name), `transition` | | v1 |
| `w.revealer` | `GtkRevealer`. Container (one child): slides or fades the child in and out | `reveal`, `transition`, `duration`; one child | | v1 |
| `w.separator` | `GtkSeparator`. Leaf: a thin line between items | `orientation` | | v1 |
| `w.label` | `GtkLabel`. Leaf: text | `text` or `markup`, `max_chars` (ellipsized), `wrap`, `xalign` | | v1 |
| `w.icon` | `GtkImage`. Leaf: an icon from the icon theme | `name` (themed, symbolic aware), `app_id` (icon lookup with overrides), `fallback` | | v1 |
| `w.image` | `GtkPicture`. Leaf: a picture scaled to fit, e.g. album art | `src`: path, `file://`, `https://` (fetched async, cached) or a texture; `fit` (`contain`, `cover`) | | v1 |
| `w.progress` | `GtkLevelBar`. Leaf: a bar filled to a level | `value`, `min`, `max`, `marks = { warn = 70, alarm = 90 }` (become `block.warn` etc. in CSS), `orientation` | | v1 |
| `w.spinner` | `GtkSpinner`. Leaf: a busy indicator | `spinning` | | v1 |
| `w.graph` | Own widget, drawn with `GskPath`. Leaf: a sparkline, area or bar chart | `values` (array), `kind` (`line`, `area`, `bars`), `min`, `max`, `reference`, `smooth` | | v1 |
| `w.calendar` | `GtkCalendar`. Leaf: a month grid with day selection | `date`, `week_numbers`, `marked` (days) | `on_select(date)` | v1 |
| `w.button` | `GtkButton`. Container (one child), or leaf with `label`/`icon`: a clickable area | `label`, `icon`, or one child | `on_click` (also keyboard activation) | v1 |
| `w.slider` | `GtkScale`. Leaf: a draggable value, e.g. volume | `value`, `min`, `max`, `step`, `orientation` | `on_change(v)` | v1 |
| `w.switch` | `GtkSwitch`. Leaf: an on/off toggle | `active` | `on_toggle(active)` | v1 |
| `w.each` | None. Structure: one child in its parent per list item | `items` (signal of a list), `key` (field or function), `row(item)` | | v1 |
| `w.show` | None. Structure: a child in its parent while a condition holds | `when`, `child` (function), `fallback` (function) | | v1 |
| `w.match` | None. Structure: a child in its parent, chosen by a value | `value`, `cases = { [v] = function }`, `default` | | v1 |
| `w.entry` | `GtkEntry`. Leaf: a one-line text field | `text`, `placeholder`, `password` | `on_change`, `on_submit` | Later (#70) |
| `w.canvas` | `GtkDrawingArea`. Leaf: free drawing from Lua | `draw(ctx, w, h)` with a small drawing API | | Later |
| `w.select` | `GtkDropDown`. Leaf: pick one item from a list | `items`, `selected` | `on_select` | Later |
| Rich tooltips | `GtkTooltip` with a widget. Container: a tooltip that holds any widget | `tooltip = <widget>` | | Later |
| Virtualized lists | `GtkListView`. Container: builds only the rows on screen | for thousands of rows | | Later, if `w.each` in `w.scroll` is too slow |

Notes:

- **`visible`, `w.show`, `w.revealer`.** `visible` keeps the widget built and hidden. `w.show` and
  `w.match` build a branch only when it's chosen and dispose of it (and its signal subscriptions)
  when it isn't; branches are functions so unused ones cost nothing. `w.revealer` keeps its child
  built and animates it in and out, which is what expand-in-place detail panes need.
- **Structure primitives aren't widgets.** `w.each`, `w.show` and `w.match` insert children into the
  container they sit in. Used where a single widget is expected (`dropdown = w.each {...}`), they
  are wrapped in a `w.column`. `w.each` keeps the rows whose key is unchanged and only builds or
  drops the others; `row` is called once per key. So that a kept row still sees new data (a
  notification's body replaced, a network's signal strength), `row` receives its item as a signal,
  which `w.each` updates whenever the item under that key changes:
  `row = function(net) return w.label { text = net:map(function(n) return n.ssid end) } end`.
- **`w.list` is dropped.** With click-only dropdowns a list is `w.each` in a `w.column`, inside a
  `w.scroll` when it's long. `GtkListBox` would add selection and keyboard navigation that the bar
  can't use without keyboard focus.
- **Inputs are controlled.** `w.slider` and `w.switch` show their `value`/`active` signal; user input
  calls the handler, and the widget follows the signal when the service confirms. While the pointer
  holds the slider, incoming values are ignored so it doesn't jump, and `on_change` is throttled.
- **Images.** One `src` prop dispatches on the scheme: MPRIS art URLs are either `file://` or
  `https://`. Raw pixel data from D-Bus (notification `image-data`, tray pixmaps) is turned into an
  opaque texture by the service, and `src` accepts that too. Icons are `w.icon`, never `w.image`.
- **`w.graph`.** It draws the array it's given; keeping history is Lua's job, with a helper
  `bar.history(signal, n)` that returns a signal of the last `n` samples. `min`/`max` default to the
  data's range; set them so overlaid graphs (in `w.overlay`) share a scale. `reference` draws a
  dashed line (a stock's previous close). Colours come from CSS (`color` for the line, with the fill
  derived from it; `.reference` for the dashed line). One series per graph in v1; multi-series later.
- **`w.progress` uses `GtkLevelBar`**, not `GtkProgressBar`, because its named offsets give the
  warn/alarm thresholds the reference meters use, styled per block in CSS.
- **Animation** is CSS (transitions and `@keyframes`, both supported by GTK CSS) plus `w.revealer`
  and `w.stack` transitions. A badge bounce is a class toggled for a moment. Property animation from
  Lua is not planned.
- **`w.calendar`** is GTK's, styled with CSS; a fully custom calendar can be built from `w.grid` and
  `w.each`.

## Theming

Styling is plain GTK CSS, hot-reloaded on save, with palettes as `@define-color` files so matugen or pywal can generate them.

**Conventions**

- Every widget gets a type class (`.module`, `.volume`, `.github`) and an optional `id`
- State is expressed as classes the widget sets: `.alert`, `.muted`, `.active`, `.charging`, `.empty`
- Dropdowns are `popover.dropdown` with the module's class, so each can be styled separately
- A shipped base stylesheet defines the palette names (`@surface`, `@primary`, `@warning` …); user CSS overrides it
- Theme switching at runtime = swap the palette file; no restart

Example `style.css`:

```css
@import url("colors.css");   /* @define-color primary …, from matugen */

.bar                       { background: alpha(@surface, 0.85); border-radius: 12px; }
.module:hover              { background: alpha(@primary, 0.12); transition: 150ms; }
.module.github.alert       { color: @warning; }
popover.dropdown           { background: @surface; border-radius: 16px; padding: 12px; }
.volume slider highlight   { background: @primary; }
```

Limits to document: no flexbox or grid, no `:has()`, and GTK's own property names (e.g. `-gtk-icon-size`).

### Layout lives in the config; looks live in CSS

GTK CSS styles widgets but can't arrange them. It has no `display: flex`, `grid`, `order` or `position`; placement comes from GTK container widgets, which `init.lua` creates.

| `init.lua` (layout) | `style.css` (looks) |
| --- | --- |
| Which modules exist, and in which section (left, center, right) | Bar background, transparency, corner radius |
| Their order, and which ones are grouped together | Spacing, padding, sizes |
| A row or a column (e.g. two-line stats) | Colors per state (`.battery.charging`, `.github.alert`) |
| What a dropdown contains, and in what arrangement | Dropdown card style, hover effects, transitions |
| Per-monitor differences | Fonts and icon sizes |

Moving the clock from center to right is a config edit:

```lua
center = { },
right  = { w.clock {}, w.tray {} },
```

Making it bold and accent-colored, with a pill on hover, is pure CSS:

```css
.clock        { font-weight: bold; color: @primary; }
.clock:hover  { background: alpha(@primary, 0.15); border-radius: 999px; }
```

Consequence: a shared theme (a CSS file) can restyle a bar completely but can't rearrange it; sharing a layout means sharing config. If themes should also change layout, a theme would need a Lua layout section. Only web technology has CSS that does layout, at a much higher memory cost.

## Effort and milestones

For one experienced developer: about 8 weeks to a daily-drivable bar, and 6 to 9 months to a 1.0 with a frozen Lua API. Building on Quickshell instead takes 3 to 6 weeks. These are rough estimates; Ashell and Ironbar took 3 to 4 years and 80 to 100 contributors to reach their current state.

| Workstream | Estimate (weeks) | Notes |
| --- | --- | --- |
| Core: bars per output, module registry, config and CSS hot reload | 2–3 |  |
| Dropdown system: anchoring, dismissal, keyboard focus | 2–3 | Popovers on every compositor (spike #5); no overlay path |
| Lua runtime and widget API | 4–6 | The hardest part to get right |
| Compositor backends: Hyprland first, then Niri, then Sway | 3–4 | Hyprland in phase 1, Niri with fallbacks in phase 2, Sway and generic in phase 3; the generic backend is built in phase 1 for CI |
| Services: PipeWire, NetworkManager, BlueZ, UPower, MPRIS | 4–6 | Was 6–8; reduced by reusing crates (see Dependencies) |
| Tray: StatusNotifierItem + dbusmenu | 1–2 | Everyone underestimates it; was 2–3 before choosing the system-tray crate |
| Graphs, sparklines, images, calendar | 1–2 |  |
| App icons: app\_id to icon lookup | 1 | Exact .desktop id, case-insensitive, StartupWMClass, reverse-DNS tail, generic; all XDG\_DATA\_DIRS incl. Flatpak; cached; Lua overrides (icons = { \["^steam\_app\_"\] = "steam" }) |
| Monitors: matching and hotplug | 1 | output matches a connector or the monitor's model/description, since connector names change with docks; bars follow hotplug (R8) |
| Fullscreen handling | 0.5 | Compositor default; hide\_on\_fullscreen option via IPC, reported as a capability; IPC show/hide for keybinds. Default behaviour per compositor to verify |
| Editor support: LuaLS annotations, lunebar init and check | 1 | Annotations generated from the Rust API so they can't drift; init writes a starter config and .luarc.json; check validates a config without starting the bar |
| Docs, packaging, examples | ongoing |  |

```mermaid
---
title: Six phases, each ending in something runnable
config:
  flowchart:
    wrappingWidth: 400
---
flowchart TB
  p0["<b>0: Foundations</b><br/><small>Dev environment, CI, PR-only main<br/>Validation spikes<br/>Design brainstorms</small>"]
  g0{{"<small>CI green on an empty crate;<br/>main protected by a pre-push hook;<br/>every brainstorm decided</small>"}}
  p1["<b>1: Core runtime</b><br/><small>Bars per output, Lua runtime, async bridge<br/>Reactivity, first primitives, CSS<br/>Safe hot reload, generic backend, CLI/IPC</small>"]
  g1{{"<small>Lua-configured clock + workspaces bar<br/>runs on headless Sway in CI</small>"}}
  p2["<b>2: Hyprland daily driver</b><br/><small>Hyprland backend, dropdowns<br/>All standard widgets and services, tray<br/>Lua I/O APIs, LuaLS annotations</small>"]
  g2{{"<small>The author replaces the Quickshell bar<br/>on Hyprland, custom widgets ported</small>"}}
  p3["<b>3: Niri</b><br/><small>Niri backend<br/>Dropdowns are popovers, as on Hyprland</small>"]
  g3{{"<small>Daily-drivable on Niri</small>"}}
  p4["<b>4: Sway</b><br/><small>Sway backend through i3 IPC</small>"]
  g4{{"<small>Modes and keyboard layout<br/>work on Sway</small>"}}
  p5["<b>5: 1.0</b><br/><small>API freeze, lunebar init, example widgets<br/>Screenshot tests, docs, COPR<br/>Live performance check</small>"]
  g5{{"<small>1.0 released on COPR</small>"}}

  %% One row per phase: the phase, then its exit criterion. Rows link to rows so each keeps its
  %% own LR direction (Mermaid ignores a subgraph's direction when its nodes link outside it).
  subgraph r0[" "]
    direction LR
    p0 -- "&nbsp;done when&nbsp;" --> g0
  end
  subgraph r1[" "]
    direction LR
    p1 -- "&nbsp;done when&nbsp;" --> g1
  end
  subgraph r2[" "]
    direction LR
    p2 -- "&nbsp;done when&nbsp;" --> g2
  end
  subgraph r3[" "]
    direction LR
    p3 -- "&nbsp;done when&nbsp;" --> g3
  end
  subgraph r4[" "]
    direction LR
    p4 -- "&nbsp;done when&nbsp;" --> g4
  end
  subgraph r5[" "]
    direction LR
    p5 -- "&nbsp;done when&nbsp;" --> g5
  end
  r0 --> r1 --> r2 --> r3 --> r4 --> r5

  classDef main stroke-width:2px
  class p2 main
  classDef row fill:none,stroke:none
  class r0,r1,r2,r3,r4,r5 row
```

**GTK4 baseline (measured in #6).** A one-clock gtk4-layer-shell bar (`tools/bench/gtkmin`) uses 25 MB PSS headless with GTK's default Vulkan renderer, 16 MB with `GSK_RENDERER=cairo` (the low-memory option) and 49 MB with `ngl`; a second output adds under 1 MB. That leaves most of R9's 60–150 MB for widgets, services and Lua. Headless figures run low (the Quickshell config: 135 MB headless, 166 MB live on Niri), so re-measure the final candidate live. Details in `docs/research/notes.md`.

**CI from phase 1: headless Sway only.** Sway runs headless out of the box (`tools/bench/run.sh`), so CI runs the bar on it with the generic backend from the start. Sway's gaps are the same as Niri's (no blur, no focus grab); SwayFX users get blur from SwayFX's own config. The Hyprland and Niri backends are tested locally, on the author's machines, not in CI.

Spike #7 found both can run on a GPU-less runner, but only with workarounds not worth carrying (`spikes/headless-ci` has the scripts):

- Niri has no headless mode outside its own tests. It runs nested (winit) inside headless Sway with software GL. Ubuntu doesn't package it; the duxlabs PPA does, but the runner's apt reads only `amd64v3` indexes, so the `.deb`s have to be fetched by hand.
- Hyprland has no headless-only mode: Aquamarine needs a KMS device and a libseat session, and won't nest in Sway (it needs `xdg_wm_base` v6; Sway 1.12 has v5). On a runner it starts with the `vkms` kernel module and `seatd`, and `hyprctl` and layer-shell work, but screenshots hung (not investigated). Ubuntu's package is 0.53, far behind (0.57 here), and Hyprland advises against it.

- [ ] Smoke tests: the bar starts, its layer surface maps, workspaces update, config reload swaps cleanly
- [ ] CSS screenshot tests: `grim` captures the bar (headless Sway supports screencopy) and CI diffs it against reference images

## Implementation plan

Six phases, each a GitHub milestone with its issues ([milestones](https://github.com/ankurs47/lunebar/milestones)). Every phase ends with something runnable; Phase 0 settles the design questions before code depends on them.

| Phase | Goal | Exit criterion | Issues |
| --- | --- | --- | --- |
| 0: Foundations | Dev environment, CI, PR-only `main`, validation spikes, design brainstorms | CI green on an empty crate; `main` protected by a local pre-push hook (a server-side ruleset once the repo is public); every brainstorm decided and recorded here | 19 |
| 1: Core runtime | Bars per output, Lua runtime and async bridge, reactivity, first primitives, CSS, safe hot reload, generic backend, CLI/IPC | A Lua-configured clock + workspaces bar runs on headless Sway in CI | 14 |
| 2: Hyprland daily driver | Hyprland backend, dropdowns, all standard widgets and services, tray, Lua I/O APIs, LuaLS annotations | The author replaces the Quickshell bar on Hyprland, custom widgets ported | 20 |
| 3: Niri | Niri backend; dropdowns are popovers, as on Hyprland | Daily-drivable on Niri | 3 |
| 4: Sway | Sway backend through i3 IPC | Modes and keyboard layout work on Sway | 1 |
| 5: 1.0 | API freeze, `lunebar init`, example widgets, screenshot tests, docs, COPR, live performance check | 1.0 released on COPR | 7 |

Labels: `type:*` (feature, brainstorm, spike, infra, test, docs), `area:*` (core, lua-api, widgets, dropdowns, services, tray, compositor, theming, perf, ci, dev-env, repo, packaging) and `compositor:*` (hyprland, niri, sway, generic).

## Risks and open questions

The biggest risk is the Lua API: once people write widgets against it, it's expensive to change.

| Risk | Impact | Mitigation |
| --- | --- | --- |
| Lua API churn breaks user configs | High | Version the API (`bar.api = 1`); dogfood it by writing every built-in widget in it before 1.0 |
| A compositor breaks popup grabs on layer-shell surfaces | Medium | Verified on Niri 26.04 and Hyprland 0.57.2 (spike #5); rerun spikes/popover-grab on new releases. Layer-shell overlays with a click-catcher remain the known fallback |
| Tray (StatusNotifierItem + dbusmenu) edge cases | Medium | Budget 2–3 weeks; test with Steam, Discord, nm-applet and Electron apps |
| Compositor IPC changes (Niri, Hyprland release often) | Medium | Thin backend trait; pin crate versions; test the Hyprland and Niri backends locally against new releases (CI runs only Sway, spike #7) |
| GTK4 memory per monitor | Low–medium | Measure early; one process, shared CSS provider |
| Lua code blocking the UI | Medium | Instruction-count hooks (Lua 5.4); callbacks run as coroutines, so HTTP and D-Bus never block the main loop; warnings for slow callbacks |

**Open questions:** none at the moment.
