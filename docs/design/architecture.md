# Architecture

One Vala process runs a GTK4 main loop with an embedded GJS (JavaScript) runtime. Services and
compositor backends are Vala objects on the same loop, talking to their daemons asynchronously
through GIO, and both built-in and custom widgets read them through GObject introspection. Why
Vala and GJS: [language.md](language.md).

```mermaid
---
title: Config code and built-in widgets share one runtime and one services layer
config:
  flowchart:
    wrappingWidth: 400
---
flowchart TB
  cfg["<b>init.js</b><br/><small>Your config: layout, module options, custom widgets and services<br/>JavaScript; the bar restarts when it changes</small>"]
  css["<b>style.css + palette</b><br/><small>Classes and states: .alert, :hover<br/>--accent etc. palette from matugen</small>"]
  rt["<b>JS runtime</b><br/><small>GJS, one context<br/>Reactive state, timers, HTTP, D-Bus, sockets<br/>Built-in widgets, embedded in the binary</small>"]
  svc["<b>Services</b><br/><small>Vala, async on the GLib loop<br/>Audio, network, Bluetooth, power,<br/>media, tray, system stats</small>"]
  wd["<b>Widgets and dropdowns</b><br/><small>Built-in and custom, written in one API<br/>Anchored popovers on every compositor</small>"]
  cmp["<b>Compositor backends</b><br/><small>Hyprland IPC first; Niri, then Sway<br/>Generic: ext-workspace, toplevel list</small>"]
  gtk["<b>GTK4 windows</b><br/><small>gtk4-layer-shell: one bar per output, per-output layouts<br/>GSK GPU rendering; CSS provider reloads styles on save</small>"]

  cfg --> rt
  svc -- "&nbsp;&nbsp;GObject properties, via introspection&nbsp;&nbsp;" --> rt
  rt --> wd
  cmp -- "&nbsp;&nbsp;workspaces, windows&nbsp;&nbsp;" --> wd
  wd --> gtk
  css --> gtk

  classDef main stroke-width:2px
  class rt main
```

The JS runtime is the centre of the design. Built-in widgets go through it too, which keeps the
API honest. Dropdowns are GTK popovers on every compositor, Niri included (spike #5).

**Vala, GJS and the event loop.** Everything runs on GTK's main loop. Services reach their daemons
with GIO's async APIs (D-Bus proxies declared as Vala interfaces, libsoup for HTTP and WebSockets,
GIO sockets for compositor IPC), so there are no worker threads or channels for normal work;
anything genuinely blocking runs in a GLib thread pool and reports back on the loop. Vala exposes
Lunebar's API as GObject classes, and valac's introspection output gives GJS bindings for all of
it: properties with `notify`, signals, list models, and `async` methods that JS awaits as Promises
(errors arrive as exceptions). Config code is the user's own and runs unsandboxed with full access
to introspection, so it can use GTK, GLib, Gio and Soup directly as well as Lunebar's API.

**One executable.** The built-in JS (widgets, the default config), the default CSS, icons and the
API's typelib are compiled into the binary as GResources. At startup the binary loads its typelib
from its own resources into GJS's repository, and GJS imports built-in modules from
`resource:///` URLs. A release is one executable plus system libraries (spike in `spikes/gjs/`).

**Keeping the main loop responsive.** JS shares the loop with drawing and input, and a loop only
switches tasks when one awaits. Waiting on I/O costs nothing; JS that computes for long, or calls a
synchronous API, freezes the bar. Measured costs leave plenty of room (a Home Assistant event takes
10.6 µs in GJS; a GTK call from JS costs about 1.4 µs), so the rules are about the cases that go
wrong:

- **Async APIs only.** Lunebar's own API never waits synchronously: a call returns at once or
  returns a Promise. Config code uses the async forms of GIO, Soup and subprocess calls; the docs
  say so, and examples never use `_sync` functions or `GLib.spawn_command_line_sync`. This is a
  convention, not a sandbox.
- **A watchdog names stalls.** Each main-loop iteration bumps a heartbeat, and Lunebar records
  which callback it last entered; a watchdog thread logs `main loop stalled 1.2 s in
  widgets/github.js (on_click)` when the heartbeat stops. It can't interrupt a stuck call, but it
  names the culprit. Thresholds and how it works are in [diagnostics.md](diagnostics.md#slow-callbacks-and-the-watchdog).
- **Garbage collection is SpiderMonkey's** incremental, generational collector. Large data stays in
  Vala where possible: services expose fields as properties rather than handing JS raw payloads.
- **Service updates are batched per frame** where a reactive flush is involved, so a burst of
  property changes causes one redraw.

**Threads, and avoiding deadlock.** JS runs on the main thread only, in one context, with no locks.
The only other threads are a GLib thread pool that Vala code uses for blocking or CPU-heavy work
(ddcutil's 0.3 s DDC/CI calls, image decoding, picking fields out of a large payload); config code
reaches it through utilities that return a Promise, so the main loop keeps running while the work
happens. A promise only helps if the work really is off the main loop: a Vala function that works
synchronously and then resolves a promise still blocks. Deadlock needs threads waiting on each other,
so the rules keep that from arising:

- **The main thread never waits on a worker.** No joins, no synchronous waits, no locks held while
  waiting. A worker hands its result back to the main loop (an idle callback), which resolves the
  promise.
- **Workers never wait on each other.** A pool task does one self-contained job and never blocks on
  another task; with a bounded pool, two tasks waiting on each other would wait forever.
- **Only the main thread touches what JS can see.** Workers don't emit signals, change properties or
  call into JS; they pass results to the main loop. (GJS refuses calls from other threads.) Results
  should be small, since turning them into JS values is main-thread work.
- **No synchronous D-Bus calls.** A synchronous call that ends up needing the bar itself to answer
  (the StatusNotifierWatcher it hosts, say) would block the loop that has to reply, until GIO's 25 s
  timeout. GIO's async API only.
- **No nested main loops.** Nothing runs a main loop inside a callback to wait for something.
- **Everything that waits has a timeout.** `bar.http` requests, D-Bus calls and WebSocket requests
  fail after a timeout instead of waiting forever, so a server that never replies stalls only the
  one async function awaiting it, never the bar. Two JS functions awaiting each other is a bug that
  hangs both, but takes no locks.
- **The watchdog** (above) catches a stopped main loop if anything slips through.

**Reload and errors.** The bar restarts its own process when the config or CSS changes, by
re-executing itself with the same pid; the IPC socket stays open across it
([ipc.md](ipc.md#single-instance-and-restarts)). File
events are debounced by about 150 ms, since editors save by writing a temp file and renaming it.
The config changes rarely once settled, so a brief flicker is acceptable, and a restart guarantees
clean state. In-process reload doesn't fit: a fresh `GjsContext` can't load GTK a
second time (GObject types can't be unregistered), and re-importing modules in one context leaves
anything the old generation created outside tracked APIs running ([language.md](language.md)).

| Case | Behaviour |
| --- | --- |
| Config error at startup (syntax, exception at load, malformed config) | Start with the built-in default config (workspaces, clock, tray) instead of exiting, and show the error |
| Config edited into a broken state | Check the new config first (`lunebar check` in a child process); restart only if it loads, otherwise keep the running bar and show the error |
| CSS error | Load into a new style provider first; on parse errors keep the old provider, otherwise swap (CSS can reload in place without a restart) |
| Runtime error in a callback | Logged, never fatal; the widget gets an `.error` class |

Errors show in the `w.errors` widget on the bar, whose dropdown gives the message with
`file:line`; config and CSS errors clear when fixed, and a failed edit also sends a desktop
notification. The log, the widget and the inspection commands are in
[diagnostics.md](diagnostics.md). Services reconnect on restart; at bar scale that's milliseconds (a D-Bus proxy is about
0.6 ms, a WebSocket handshake a few). Values chosen at runtime survive restarts through
`bar.persist(key, init)` ([api.md](api.md#saved-state)).

**Dependencies.** Prefer GNOME's own libraries and thin GIO D-Bus proxies; write small Vala
bindings (`.vapi`) for C libraries that lack them. LGPL libraries (Astal, GNOME's) may be linked
dynamically; MIT code may be reused with attribution; GPL code is read only. Check each library's
licence and recent activity before the first commit that uses it.

| Area | Library or approach | Notes |
| --- | --- | --- |
| UI | GTK4, gtk4-layer-shell | Both ship Vala bindings and typelibs |
| Scripting | GJS (`libgjs`, SpiderMonkey) | Embedded; one context per process |
| D-Bus: NetworkManager, UPower, power profiles, MPRIS, logind, BlueZ | GIO D-Bus proxies from `[DBus]` interfaces | Typed proxies with cached properties; libnm and upower-glib are alternatives |
| Tray (StatusNotifierItem + dbusmenu) | Own SNI host over GIO D-Bus | Astal's Tray library (LGPL) as a reference or a dependency |
| Audio | WirePlumber (`libwireplumber`, GObject) or libpulse with its GLib main loop | Both reachable from Vala; choose in the audio issue |
| Niri, Sway, Hyprland IPC | Own clients over GIO sockets | JSON via json-glib, or yyjson through a small binding where speed matters |
| Generic protocols (ext-workspace, foreign-toplevel) | `wayland-client` + `wayland-scanner` C code on GDK's connection | Needs a small `.vapi`; not reachable from JS, one reason services are Vala |
| HTTP, WebSocket | libsoup 3 | Async with `yield` in Vala, Promises in JS |
| `.desktop` parsing, icons | `GDesktopAppInfo`, GTK's IconTheme | Own icons: a curated set of Pictogrammers MDI (Apache-2.0) and Octicons (MIT) SVGs, embedded ([icons.md](icons.md)) |
| Secrets (`bar.secret`) | libsecret | GObject, with introspection |
| Files, time | `GFileMonitor`, `GDateTime` |  |

**Capabilities (R11).** Each compositor backend implements one interface and returns a capability
set when it starts; Wayland protocol support is probed from the registry at the same time. Widgets
and dropdowns read these capabilities rather than the compositor's name, so a new compositor only
needs a backend, never changes to widgets. A missing capability is logged once at startup, never
as a repeated error. The set, per-backend table and fallbacks are in [capabilities.md](capabilities.md).

**Memory baseline.** A one-clock gtk4-layer-shell bar uses 25 MB PSS headless in Vala (the same as
C); 45 MB in GJS, the realistic floor for Lunebar since it embeds GJS. GTK's default Vulkan renderer is used; `GSK_RENDERER=cairo` cuts the
GTK baseline to 16 MB. Everything sits well inside R9's 60–150 MB. Headless figures run low (the
Quickshell config: 135 MB headless, 166 MB live on Niri), so re-measure the real bar live. Details
in `docs/research/notes.md`.
