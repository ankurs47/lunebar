# Architecture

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

**Keeping the main loop responsive.** Lua shares the GLib main loop with drawing and input, and a
loop only switches tasks when one suspends. A coroutine waiting on I/O costs nothing; Lua that is
running, or stuck in a blocking call, freezes the bar. Measured costs (calls in nanoseconds, a
small JSON message in about 6 µs; `docs/research/notes.md`, "Lua costs") leave plenty of room, so
the rules are about the cases that go wrong:

- **Blocking calls are async.** The instruction-count hook only fires between Lua instructions, so
  it can't stop a C function that waits. Inside callbacks, the standard library's blocking calls
  (`io.open`, file reads and `io.lines`, `io.popen`, `os.execute`) are replaced with versions that
  run on tokio (`spawn_blocking`) and suspend the coroutine, so ordinary code like reading a
  `/sys` file still works and reads sequentially. Nothing in `bar.*` waits synchronously: a function
  either returns at once (reading a signal, a setter) or is async.
- **The sandbox removes the rest.** No stdin (`io.read`, `io.stdin`); `print` goes to Lunebar's
  logger, which writes from another thread; `os.exit` raises an error; Lua C modules
  (`package.loadlib`, `.so` on `package.cpath`) can't be loaded, since native code can block or
  crash with no guard.
- **Config load still blocks.** Loading needs files (`require`, a palette), so at the top level of
  `init.lua` the standard library is the ordinary blocking one, and a reload is built beside the old
  bar but on the same thread. The docs say: never run commands at load; use `bar.process` or
  `bar.poll`.
- **Slow callbacks are named.** A run (one resume) longer than about 8 ms, half a frame, logs a
  warning with `file:line`. The 200 ms budget stays as the runaway stop.
- **A watchdog catches what slips through.** Each main-loop iteration bumps a heartbeat and records
  the running callback in an atomic; a watchdog thread logs `main loop stalled 1.2 s in
  widgets/github.lua:14 (on_click)` when the heartbeat stops. It can't interrupt C code, but it
  names the culprit.
- **Garbage collection is incremental,** with steps run from a low-priority GLib idle callback so
  the work falls between frames, and never a full collect. Generational mode paused for 43 ms on a
  50 MB heap; incremental stayed under 3.5 ms. Large data stays in Rust: only the fields Lua reads
  become tables.
- **Service updates are capped per frame.** The flush runs just above GTK's redraw priority, so the
  service channel is drained for at most about 4 ms per frame and the rest waits for the next one.
  A flush itself is never split, since a partial flush would show old and new values together.
- **The reactive runtime doesn't depend on GLib.** Flushes are scheduled through a small executor
  trait (GLib on the main thread), so a second VM can later run custom services on a tokio thread
  of its own ([services.md](services.md), "Later: a services VM").

**Why one VM per thread.** A Lua VM is one unsynchronised heap (one collector, string table and
registry; `lua_lock` is empty by default), so only one thread may run it at a time. Every
embeddable runtime works this way per instance (V8 and QuickJS isolates, Python's GIL). A global
lock (mlua's `send` feature) gives thread-safe access, not parallelism, and costs a lock on every
call in every VM. Parallelism and isolation come from separate VMs that exchange plain data, which
is the route for a services VM. Lunebar needs isolation, not parallelism: the measured Lua work is
microseconds per event.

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

**GTK4 baseline (measured in #6).** A one-clock gtk4-layer-shell bar (`tools/bench/gtkmin`) uses 25 MB PSS headless with GTK's default Vulkan renderer, 16 MB with `GSK_RENDERER=cairo` (the low-memory option) and 49 MB with `ngl`; a second output adds under 1 MB. That leaves most of R9's 60–150 MB for widgets, services and Lua. Headless figures run low (the Quickshell config: 135 MB headless, 166 MB live on Niri), so re-measure the final candidate live. Details in `docs/research/notes.md`.
