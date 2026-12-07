# Architecture

One Rust process runs a GTK4 main loop with an embedded QuickJS-ng (JavaScript) runtime. Services
and compositor backends are Rust objects on the same loop, talking to their daemons asynchronously
through `gio`, and both built-in and custom widgets reach them through a handle bridge that carries
only plain values. Why Rust and QuickJS-ng: [language.md](language.md).

```mermaid
---
title: Config code and built-in widgets share one runtime and one services layer
config:
  flowchart:
    wrappingWidth: 400
---
flowchart TB
  cfg["<b>init.js</b><br/><small>Your config: layout, module options, custom widgets and services<br/>JavaScript; reloaded in process when it changes</small>"]
  css["<b>style.css + palette</b><br/><small>Classes and states: .alert, :hover<br/>--accent etc. palette from matugen</small>"]
  rt["<b>JS runtime</b><br/><small>QuickJS-ng, one runtime per config generation<br/>Reactive state, timers, HTTP, D-Bus, sockets<br/>Built-in widgets, embedded in the binary</small>"]
  svc["<b>Services</b><br/><small>Rust, async on the GLib loop<br/>Audio, network, Bluetooth, power,<br/>media, tray, system stats</small>"]
  wd["<b>Widgets and dropdowns</b><br/><small>Built-in and custom, written in one API<br/>Anchored popovers on every compositor</small>"]
  cmp["<b>Compositor backends</b><br/><small>Hyprland IPC first; Niri, then Sway<br/>Generic: ext-workspace, toplevel list</small>"]
  gtk["<b>GTK4 windows</b><br/><small>gtk4-layer-shell: one bar per output, per-output layouts<br/>GSK GPU rendering; CSS provider reloads styles on save</small>"]

  cfg --> rt
  svc -- "&nbsp;&nbsp;plain values, through the bridge&nbsp;&nbsp;" --> rt
  rt --> wd
  cmp -- "&nbsp;&nbsp;workspaces, windows&nbsp;&nbsp;" --> wd
  wd --> gtk
  css --> gtk

  classDef main stroke-width:2px
  class rt main
```

The JS runtime is the centre of the design. Built-in widgets go through it too, which keeps the
API honest. Dropdowns are GTK popovers on every compositor, Niri included (spike #5).

**Rust, QuickJS-ng and the event loop.** Everything runs on GTK's main loop. Services reach their
daemons with `gio`'s async APIs (D-Bus, sockets for compositor IPC, subprocesses, file monitors),
driven as futures on GLib's main context (`glib::MainContext::spawn_local`), so there is no second
executor and no channels for normal work; anything genuinely blocking runs on Lunebar's thread pool
and reports back on the loop. JS sees none of this directly: it calls host functions that take and
return plain values, and Rust calls back into JS through one `dispatch` function
([The bridge](#the-bridge)). Config code is the user's own and runs unsandboxed, but the API is its
only way out of the engine: there is no `gi://`, and GTK, GLib and Gio aren't visible to JS.

**One executable.** The built-in JS (the layer, built-in widgets, the default config), the default
CSS and themes are compiled into the binary with `include_str!`, from a table `build.rs` generates
by walking `js/` and `data/`, so a new file needs no registration. Icons are the exception: GTK's
icon theme looks icons up by resource path, so `build.rs` compiles `data/icons/` into a GResource
(`glib-build-tools`) that is registered at startup ([icons.md](icons.md)). A release is one
executable plus GTK4, GLib and gtk4-layer-shell.

**Keeping the main loop responsive.** JS shares the loop with drawing and input, and a loop only
switches tasks when one awaits. Waiting on I/O costs nothing; JS that computes for long freezes the
bar. Measured costs leave room (a signal update reaching a label takes 3.7 µs, a host call about
120 ns, a Home Assistant event 65 µs), so the rules are about the cases that go wrong:

- **Async APIs only.** Lunebar's API never waits synchronously: a host call returns at once or
  returns a Promise. With no `gi://`, config code has no synchronous I/O to reach for.
- **A watchdog names stalls and stops runaway JS.** Each entry into JS records its site; a watchdog
  thread logs `main loop stalled 1.2 s in widgets/github.js (on_click)` when an entry runs long,
  and QuickJS's interrupt handler ends a JS entry that runs past 5 s with an uncatchable error, so
  `while (true) {}` costs one failed callback, not the bar ([diagnostics.md](diagnostics.md#slow-callbacks-and-the-watchdog)).
- **Memory is QuickJS's** reference counting, with a cycle collector for the rest, so most garbage
  goes at once. Large data stays in Rust where possible: services push the fields widgets read,
  not raw payloads, and `pick` reduces large results before they reach JS.
- **Service updates are batched per frame** where a reactive flush is involved, so a burst of
  changes causes one redraw.

### Threads, and avoiding deadlock

JS runs on the main thread only, with no locks. The only other threads are Lunebar's thread pool,
which Rust code uses for blocking or CPU-heavy work (ddcutil's 0.3 s DDC/CI calls, image decoding,
reading and picking fields out of a large payload), and the watchdog. Config code reaches the pool
through host functions that return a Promise, so the main loop keeps running while the work
happens. A promise only helps if the work really is off the main loop: a host function that works
synchronously and then resolves a promise still blocks. Deadlock needs threads waiting on each
other, so the rules keep that from arising:

- **The main thread never waits on a worker.** No joins, no blocking receives, no locks held while
  waiting. A worker hands its result back to the main loop, which resolves the promise.
- **Workers never wait on each other.** A pool task does one self-contained job and never blocks on
  another task; with a bounded pool, two tasks waiting on each other would wait forever.
- **Only the main thread touches what JS can see.** The compiler enforces this: GTK objects, the
  bridge and services are `!Send`, and pool work must be `Send + 'static`, so a worker can only
  return a value. Results should be small, since turning them into JS values is main-thread work.
- **No synchronous D-Bus calls.** A synchronous call that ends up needing the bar itself to answer
  (the StatusNotifierWatcher it hosts, say) would block the loop that has to reply, until GIO's 25 s
  timeout. `gio`'s async API only.
- **No nested main loops.** Nothing runs a main loop inside a callback to wait for something.
- **Everything that waits has a timeout.** `bar.http` requests, D-Bus calls and WebSocket requests
  fail after a timeout instead of waiting forever, so a server that never replies stalls only the
  one function awaiting it, never the bar. Two JS functions awaiting each other is a bug that
  hangs both, but takes no locks.
- **The watchdog** (above) catches a stopped main loop if anything slips through.

### Reload and errors

**A config change rebuilds the runtime in process.** File events are debounced by about 150 ms,
since editors save by writing a temp file and renaming it. Then:

1. A new runtime with its own bridge loads the config, as at startup ([The JS runtime](#the-js-runtime)).
   Its bars' content is built into new widgets, not yet in any window.
2. If the config fails (a syntax error, an exception at load, an invalid value, a 10 s timeout on
   its default export), the new runtime is shut down and dropped, and the running bar stays, with
   the error shown. There is no check in a child process: loading is the check.
3. If it loads, the bars swap to the new content. A bar whose window options (output match, layer,
   position, size) are unchanged keeps its window, so its exclusive zone never drops; others are
   replaced. Then the old runtime is shut down: every handle it owns is freed (widgets removed from their parents,
   handlers disconnected, timers removed, feeds released, calls cancelled), then its `dispatch`
   function, then the runtime itself.

Everything a runtime starts goes through a handle, so shutting it down leaves nothing running, which
is what GJS couldn't promise ([language.md](language.md#the-first-stack-vala--gjs)). Services are
Rust and outlive runtimes: the old runtime's feeds linger ([services.md](services.md#lifecycle)),
the new one acquires them again, and nothing reconnects. Two runtimes are alive only for the
swap, a few MB. Rebuilding takes about a millisecond plus the config's own work.

| Case | Behaviour |
| --- | --- |
| Config error at startup (syntax, exception at load, malformed config) | Start with the built-in default config (workspaces, clock, tray) instead of exiting, and show the error |
| Config edited into a broken state | Keep the running runtime and bars, and show the error |
| CSS error | Load into a new style provider first; on parse errors keep the old provider, otherwise swap (CSS reloads without touching the runtime) |
| Runtime error in a callback | Logged, never fatal; the widget gets an `.error` class |
| JS entry over 5 s | Interrupted: an uncatchable error ends that callback, reported like any exception |

Errors show in the `w.errors` widget on the bar, whose dropdown gives the message with
`file:line`; config and CSS errors clear when fixed, and a failed edit also sends a desktop
notification. The log, the widget and the inspection commands are in
[diagnostics.md](diagnostics.md). JS state does not cross a reload: values chosen at runtime
survive it, and process restarts, through `bar.persist(key, init)` ([api.md](api.md#saved-state)),
kept in Rust and written to disk. The process itself restarts only on `lunebar --replace`
([ipc.md](ipc.md#single-instance-and-restarts)).

**Dependencies.** Prefer gtk-rs and thin `gio` D-Bus proxies; bind a C library with a small
`-sys` crate or a hand-written module only when no maintained crate exists. LGPL libraries may be
linked dynamically; MIT code may be reused with attribution; GPL code is read only. Check each
crate's licence and recent activity before the first commit that uses it. The gtk-rs crates
(`gtk4`, `gdk4`, `gio`, `glib`) and `gtk4-layer-shell` move in lockstep: pin one gtk-rs release and
a `gtk4-layer-shell` built against it.

| Area | Library or approach | Notes |
| --- | --- | --- |
| UI | `gtk4`, `gtk4-layer-shell` | gtk-rs; GTK and gtk4-layer-shell are linked dynamically |
| Scripting | QuickJS-ng through `rquickjs` (MIT) | Compiled in; one runtime per config generation, behind `JsEngine` |
| Reactivity (signals, derives, effects) | alien-signals 3.2.1 (MIT) | Vendored unchanged in `js/lunebar/vendor/alien-signals/` with its licence; Lunebar's layer on top ([api.md](api.md#reactivity), #127). A weekly workflow (`vendor.yml`) opens an issue when npm has a newer release |
| D-Bus: NetworkManager, UPower, power profiles, MPRIS, logind, BlueZ | `gio::DBusProxy`, async, on the main loop | Cached properties and signals without a second executor; zbus was considered and would bring its own |
| Tray (StatusNotifierItem + dbusmenu) | Own SNI host over `gio` D-Bus | Astal's Tray library (LGPL) as a reference |
| Audio | libpulse with its GLib main loop (`libpulse-binding`, `libpulse-glib-binding`, MIT/Apache; libpulse itself LGPL, linked) | Chosen in #39: served by pipewire-pulse and PulseAudio alike, event-driven on the main loop with no second executor; WirePlumber has no maintained Rust bindings. `src/audio/` behind a `Backend` trait, with a fake for tests |
| Niri, Sway, Hyprland IPC | Own clients over `gio` sockets | JSON with `serde_json` |
| Generic protocols (ext-workspace, foreign-toplevel) | `wayland-client` on GDK's connection (`gdk4-wayland`) | Not reachable from JS, one reason services are Rust |
| HTTP, WebSocket | Decided in #94 | Must run on the main loop or the pool without a second executor; candidates: `async-tungstenite` on `gio`, an HTTP client over `gio` sockets and TLS, `ureq` on the pool |
| JSON | `serde_json` | Payloads cross to JS as text and are parsed there with `JSON.parse` |
| Command line | `clap` (derive, MIT/Apache) | `src/cli.rs`; its help and usage errors are clap's ([ipc.md](ipc.md#commands)) |
| `pick` (reducing large results) | `jaq` (MIT, pure Rust) | jq programs run on the pool on `serde_json` values ([api.md](api.md#reducing-large-results), #117) |
| `.desktop` parsing, icons | `gio_unix::DesktopAppInfo` (the `gio-unix` crate since gtk-rs 0.22), GTK's IconTheme; `glib-build-tools` compiles the GResource | Own icons: a curated set of Pictogrammers MDI (Apache-2.0) and Octicons (MIT) SVGs, embedded ([icons.md](icons.md)) |
| Secrets (`bar.secret`) | Secret Service over D-Bus (`oo7`, MIT, or `gio` directly) | Decided in #94 |
| Files, time | `gio::FileMonitor`, `glib::DateTime` | Clock formats stay GLib's strftime ([builtins.md](builtins.md)) |

**Capabilities (R11).** Each compositor backend implements one trait and returns a capability
set when it starts; Wayland protocol support is probed from the registry at the same time. Widgets
and dropdowns read these capabilities rather than the compositor's name, so a new compositor only
needs a backend, never changes to widgets. A missing capability is logged once at startup, never
as a repeated error. The set, per-backend table and fallbacks are in [capabilities.md](capabilities.md).

**Memory baseline.** The ported bar takes 23 MiB PSS idle in headless Sway (`tests/perf/budget.sh`,
cairo renderer), against 51 MiB for the Vala + GJS bar; the spike measured 35 vs 55 MB with
GTK's default renderer (`spikes/rust-quickjs/README.md`). QuickJS-ng itself is about 2 MB, so GTK
is the floor (a one-clock gtk4-layer-shell bar is 25 MB in C). GTK's default Vulkan renderer is used;
`GSK_RENDERER=cairo` cuts the GTK baseline to 16 MB. Everything sits well inside R9's 60–150 MB.
Headless figures run low (the Quickshell config: 135 MB headless, 166 MB live on Niri), so
re-measure the real bar live (#64).

## Source layout and internals

Settled in #87 for the first stack and revised for the port (#134).

**One crate, a library and a binary.** `src/lib.rs` is the library: everything but the CLI.
`src/main.rs` parses the command line and calls it. Integration tests link the library. Rust
visibility is ordinary: items are private or `pub(crate)` unless a test or `main.rs` needs them.
The JS API is not a Rust visibility: it is the host functions the bridge installs plus the JS layer
in `js/lunebar/`, and adding a host function is an API decision, reviewed as one.

```
Cargo.toml
build.rs                   Table of embedded JS and CSS; data/icons compiled into a GResource
src/
  main.rs                  CLI dispatch: run the bar, check, init, secret, msg (ipc.md)
  cli.rs                   The command line parsed into a `Command`
  lib.rs
  app/                     The application: runtimes and reload (#28), bar windows per placement
                           and outputs (#21), CSS providers and themes (#27), its host functions
  log/                     The `log` crate's logger, the filter and the GLib writer (diagnostics.md)
  engine/                  JsEngine, plain values, the module loader, and the QuickJS-ng
                           implementation; the only user of rquickjs
  bridge/                  One runtime: the handle table, `deliver`, and the host functions behind
                           bar.* and w.* (timers, I/O, widgets; test-only ones for `--test`)
  host/                    The Rust work behind them, testable without a runtime: the pool, pick
                           (jaq), file watches and reads, line streams and processes (#29, #117)
  services/                Service, Feeds, Setter; one module per service (#39–#47)
  audio/                   The audio server behind svc.audio: the Backend trait, libpulse (pulse/)
                           and the fake (#39)
  dbus.rs                  gio proxies for the D-Bus services: never auto-starting, following the
                           name's owner, a 5 s call timeout (#40)
  battery/                 UPower behind svc.battery: the Backend trait, the proxies, property
                           conversion and the fake (#40)
  power/                   logind and power-profiles-daemon behind svc.power: the Backend trait,
                           the D-Bus backend and the fake (#40)
  network/                 NetworkManager behind svc.network: the Backend trait, the model and its
                           conversion, the rates, nm/ (proxies, requests, waits) and the fake (#41)
  compositor/              The compositor service and its items; the Backend trait and Caps;
                           hyprland/, niri/, sway/, generic/ (#30, #34, #96, #97); generic/ holds
                           the ext-workspace and foreign-toplevel clients; niri/ the event
                           stream's state and the command requests
  wayland/                 Protocols GTK doesn't bind, on GDK's connection: the event pump (a
                           GLib source per queue), the registry probe, ext-background-effect
  widgets/                 GTK widgets of Lunebar's own: the graph (`w.graph`) and its geometry
  icons/                   The embedded set's registration, the config's icons/ overrides, the
                           glyph paintable and Nerd Font choice, the installed-apps index (#92)
  ipc/                     Socket paths, the protocol, the server (on the main
                           loop), the flock and --replace, the `lunebar msg` client and its text
                           output (#32); `bar.ipc.on`'s handlers are the bridge's (bridge/ipc.rs)
  watchdog.rs              The stall-logging thread and the interrupt deadline
  testing/                 Fakes for every seam and shared test helpers; compiled only for tests
js/                        Embedded; built-ins import as lunebar:/<path>
  lunebar/                 The JS layer: `import { w, svc } from 'lunebar'`, reactivity, w.*,
                           service wrappers, bar.service; host.js is the JS half of the bridge
    vendor/                Third-party JS, unchanged: alien-signals
    icons/                 bar.icon, the `icons` settings, codepoints.js (generated)
  widgets/                 Built-in widgets and their default dropdowns
  default/                 The default config (init.js)
data/
  style/                   base.css (theming.md)
  themes/                  Built-in themes; default/theme.css is the palette under every theme
  icons/                   The curated MDI and Octicons SVGs, their licences and CREDITS, written
                           by tools/icons/vendor.sh from tools/icons/sources.txt (icons.md)
protocols/                 Wayland protocol XML, vendored
tests/
  js.rs                    Runs each tests/js/*.js through the binary; widget tests skip (77)
                           without a display
  js/                      JS test modules and harness.js
  smoke/                   Shell scripts run inside headless Sway (tools/bench/run.sh) against the
                           real binary, one init.js per scenario, and their helpers (lib.sh)
  perf/                    Leak and budget scripts, also inside headless Sway
types/                     Declarations for tsc: the layer's globals; generated .d.ts later (#95)
```

JS sits at the top level, not under `src/`, so Biome and the `.d.ts` build see one tree and the
embedded names mirror the source paths.

### The JS engine

`src/engine/` holds the only code that knows QuickJS-ng ([language.md](language.md#swappable-engine)):

```rust
pub trait JsEngine {
    /// A fresh runtime with Lunebar's globals and module loader installed.
    fn new(loader: ModuleLoader, host: &HostTable) -> Result<Self, JsError> where Self: Sized;
    /// Imports a module and drains the jobs it queued; reports what it loaded to the loader.
    fn import(&self, specifier: &str) -> Result<(), JsError>;
    /// Calls the saved dispatch function; drains jobs afterwards.
    fn dispatch(&self, id: u32, kind: &str, payload: Value) -> Result<(), JsError>;
    /// Ends the current entry with an uncatchable error once `deadline` passes.
    fn set_deadline(&self, deadline: Option<Instant>);
    fn memory(&self) -> MemoryUsage;
    /// Frees the dispatch function; the runtime is dropped after this.
    fn shutdown(&mut self);
}
```

`Value` is Lunebar's plain value: `Null`, `Bool`, `Int`, `Float`, `String`, `Array`, `Object`.
`JsError` carries the message, the stack, and the `file:line` of the top frame, taken from the
exception at the boundary, so a report never reads "exception generated by QuickJS". The engine
installs only `__host` (the host functions, `set_dispatch` and `gc` for tests) and the host promise
rejection tracker, which reports a promise still unhandled when an entry's jobs are done
([diagnostics.md](diagnostics.md#the-error-widget)). The globals the layer needs that QuickJS-ng
doesn't provide are plain JS on host functions: `setTimeout`, `setInterval` and their clears on
GLib timers (`js/lunebar/host.js`), and `console`, routed to the log (`js/lunebar/console.js`,
[diagnostics.md](diagnostics.md#the-log)). `host.js` deletes `__host` from the globals, so config
code never sees it. Promise jobs are drained at the end of every
entry into JS, synchronously, so microtasks finish before control returns to GTK and a frame never
shows a half-applied update.

**Modules.** The engine's loader serves two kinds of module. Built-ins are embedded and named
`lunebar:/<path>` (`lunebar:/lunebar/index.js`); the bare specifier `lunebar` maps to the layer, so
`import { w } from 'lunebar'` works from any file. Config files are absolute paths (a `file://`
URL resolves to one); relative
specifiers resolve against the importing module, so the config's own imports resolve against its
folder. The loader records every file it loads, which is the list of files to watch for reload
(#28): nothing is scanned or hooked. Three kinds of file never load and are tracked by the JS
layer instead: `init.js` itself (always watched), `bar.try_import` paths that don't exist yet, and
a module that failed to compile (named by the error).

### The bridge

`src/bridge/` connects one runtime to GTK and the services. Widgets, signal handlers, timers,
cancel tokens and pending calls live in Rust tables keyed by `u32` handles; JS keeps its callbacks
in its own `Map` keyed by callback id, and Rust reaches them through one function,
`dispatch(id, kind, payload)`, saved once by the layer. GTK closures capture only ids and a
`Weak<Bridge>`, so no reference crosses the two heaps and there are no cross-heap cycles by
construction; a leak can only be a handle nobody freed, which the live counts show.

- **Host functions** are registered in a `HostTable` by name, written against plain values:
  `fn(&Bridge, Args) -> Result<Value, HostError>`. Ones that wait return a future instead; the
  bridge gives the call a callback id, JS gets a Promise for it, and the result comes back through
  `dispatch` as `ok` or `err`. The JS layer is the only caller: `js/lunebar/host.js` wraps the raw
  functions, and config code sees `bar.*` and `w.*`.
- **Re-entry.** GTK emits some signals synchronously inside a call (`set_text` → `notify`,
  `emit_clicked`, destroy), while the runtime is borrowed and JS can't be entered. A delivery that
  arrives while JS is running is queued, and the host-call wrapper runs the queue before every host
  call returns, so to JS a click handler still runs before `emit_clicked` returns. Individual host
  functions don't flush; the wrapper does it for all of them.
- **Every entry** into JS (`enter`) runs the call, drains promise jobs, runs queued deliveries, and
  repeats until both are empty.
- **Shutdown** frees every handle, the queued deliveries and the `dispatch` function, in that
  order, before the runtime is dropped; QuickJS asserts if anything is still alive.
- **Owners.** Every handle lives in one table, and `free(id)` stops any kind: a timer is removed,
  a cancel token cancelled, a task dropped, a stream closed, a widget taken out of its parent, a
  handler disconnected. The JS layer's owner tree ([api.md](api.md#reactivity)) frees what it made
  when it's disposed, so a closed dropdown or an unplugged output frees its handles at once. Tests
  compare live counts (`handle_counts`) before and after.

**Components are `gtk::Widget`s.** Each primitive is one GTK widget, and `gtk::Widget` already
carries what components share: CSS classes, name, visibility, tooltip, sensitivity, packing and
event controllers. Rather than a binding per primitive, the bridge has a few generic widget host
functions: `widget(type)` makes a primitive's widget; `set` and `get` read and write a GObject
property by name, converting the plain value by the property's type (enums by nick, `'center'`,
`'scale_down'`; a file from a path; a widget from its handle) and failing with what was expected;
`classes` adds and removes CSS classes; `place` and `remove` manage a box's children; `connect`
delivers events (`clicked`, `click` with the button, `scroll` steps, `hover`, `notify::<prop>`).
`js/lunebar/widgets/widget.js` wraps them as a `Widget` class, and the primitives are JS on it. Placement isn't shared (a bar has a layer, anchors and an
exclusive zone; a widget has a parent). The two things that are shared live in JS:

- **Common props** ([widgets.md](widgets.md): `name`, `class`, `id`, `visible`, `tooltip`, `on_*`,
  `dropdown`) are applied by one JS function that takes any widget handle and binds the reactive
  ones under the mount's owner. Every primitive uses it, and so do the bar's own options.
- **Building per mount** ([api.md](api.md#widget-syntax)): a blueprint is built into widgets with a
  `Mount` context (output, bar, owner). For each bar window, Rust asks the runtime for content
  (`build`, with the output); the layer makes the `Mount`, a `GtkCenterBox` of
  `box.left`/`.center`/`.right` whose children get `.module`, and an owner, and hands the box over
  with `set_content`. Before a window goes, Rust sends `unbuild`, and the layer disposes that
  owner, which frees the content's widgets and runs its cleanups.

### The JS runtime

JS drives; Rust starts it and reacts. `Application` creates a runtime (`JsEngine::new`) with a
fresh bridge and imports `lunebar:/lunebar/boot.js`; nothing in Rust waits on JS. Boot is the
program: it imports `$config_dir/init.js`, awaits the default export (a Promise of one is fine; 10
s limit) and validates it. At startup, a missing `init.js`, an error or an invalid config falls
back to `js/default/init.js`, with errors logged at their file and line under the source `config`.
Boot turns the config's bars into plain specs (#122, `js/lunebar/bars.js`: options checked,
`output` as a JS predicate over outputs, RegExps included; a bad value is a config error with its
path), sets the styles (`set_styles`), and starts a `BarProvider`, which registers a callback
(`place_bars`); then it reports `config_loaded`, or `config_failed`. From then on the app drives
the bars through that callback:

- `outputs`, with each connected output's `{ connector, make, model, description }`, at start,
  on hotplug and when a monitor's connector name arrives; the provider answers with `set_bars`, one
  placement per output and matching bar (`main@DP-1` and its window options).
- The app plans the windows (`app/windows.rs`, a pure function from the windows there are and the
  placements wanted): unchanged windows stay, changed ones are replaced, the rest go.
- `build` for each window without content, and `unbuild` before a window goes.

A reload runtime (`is_reload()` is true) may only report how loading went; the app ignores its
other calls until it's accepted ([Reload and errors](#reload-and-errors)). The check's exit status
(#28) goes the same way, JS calling Rust.

### Compositor backends

The compositor service (`svc.compositor`) is the public face: its fields, lists and items
(outputs, workspaces, windows) are the same whatever the compositor. Behind it, a `Backend` trait
fills them:

- `start(&self, wayland: &Connection, items: &Rc<Items>)` (a boxed future of `Result<Caps>`)
  connects, probes the Wayland globals on its own event queue, takes the first snapshot and returns
  the `Caps`. It finishes, or times out after 5 s with no capabilities, before the config runs
  ([capabilities.md](capabilities.md#decisions)).
- Each backend has one event queue on GDK's connection, the registry included. GDK reads the same
  socket, so the queue runs from a GLib source that is also ready while the queue already holds
  events, and that reads only in `dispatch`: a read between GDK's `prepare` and `check` would wait
  for GDK's own read and block the loop.
- Backends update items in place by `id` and add or remove them through the compositor's lists, so
  JS keeps each item's identity.
- Commands (`focus_workspace`, `move_to`, `power_off_monitors`, ...) are one `Command` enum,
  each naming the capability it needs. `Compositor::run` returns the missing-capability error
  without calling the backend; otherwise the backend's `run` sends it and logs a failure (the
  trait's default logs that it isn't supported).
- Selection: `LUNEBAR_BACKEND` if set, else `HYPRLAND_INSTANCE_SIGNATURE`, `NIRI_SOCKET`,
  `SWAYSOCK` in that order, else generic. A named backend that fails to start falls back to generic
  with one warning.

`Caps` is a set of `Cap`s, passed to JS as a plain object of booleans that the layer freezes into
`bar.caps`. `LUNEBAR_CAPS` is applied to it before the config runs, and the compositor's lists are
empty for a capability it removed, even when the backend fills them.

### Service base

Built-in services implement the lifecycle in [services.md](services.md#lifecycle) once, through a
shared `Service` core:

- `available`, `name`, and one instance per process, made on first access and kept across reloads.
- **A field table**: each service declares its fields once (name, type, feed, writable), its items'
  fields, its methods and events. The JS wrapper reads the table to build the service's signals, and
  the `.d.ts` generator reads the same table (#95), so the two can't drift.
- Feeds have a name and `start`/`stop`. The core implements `acquire(feed)`, `release(feed)`,
  linger timers and "connected while any feed runs". The JS wrapper acquires a field's feed while
  the field's signal has subscribers.
- **Changes are pushed** to every runtime that has the feed acquired, one delivery per snapshot,
  `{ lists, values }`: per changed list its change (`add`, `update` with the changed fields,
  `remove`, by item `id`, and the new `order` when it moved), then the changed fields' new values.
  The core keeps what it last published and diffs each snapshot against it (NaN equal to itself),
  so a runtime opened after a reload starts from the same values. JS applies the lists first, so a
  field naming an item (`focused_window`) finds one added in the same snapshot, and the whole
  snapshot lands in one reactive batch. The wrapper keeps one item object per `id`, so `w.each`
  keeps its rows.
- `hold(intent)` returns a `Hold` released on drop; intents are declared like feeds.
- A `Setter` does coalesced writes (one in flight, newest value waiting, equal values dropped) for
  writable fields.
- Options come from `services.<name>`, handed over by boot.js (`service_configure`) when the config
  loads: `linger` for any service with feeds, plus the names each service lists
  (`option_names`, `set_option`). An unknown key fails the config with the options it takes.

The always-on services have no feeds and run from construction. Custom JS services don't use the
core; the JS layer gives Rust services and `bar.service` the same shape.

**Built so far (#31, #39):** the field table, published values, the snapshot diff and per-runtime
subscriptions (`src/services/`; a subscription is a bridge handle, freed with its runtime), and the
JS wrapper (`js/lunebar/service.js`, `svc.js`), for the always-on `svc.compositor`. With `svc.audio`
(#39): `Feeds` (leases, linger, touches; a lease is a bridge handle, so a runtime that shuts down
releases its feeds), the `Setter`, writable fields (`Service::write`, writable signals in
`js/lunebar/feed.js`) and options. The JS wrapper counts each feed's readers as `bar.source` counts
its own. Holds and events come with the first service that declares one. With `svc.battery` and
`svc.power` (#40): the first D-Bus services, on gio proxies (`src/dbus.rs`), each behind a
`Backend` trait with a fake for tests (`src/battery/`, `src/power/`). With `svc.network` (#41):
async service methods (`Table::async_methods`, `Service::call_async`, `service_call_async` through
`abortable`; errors are `HostError::action_failed`), and `src/network/`, whose NetworkManager
backend reconciles proxies per object kind (`nm/objects.rs`) from a model of their cached
properties (`convert.rs`, pure and unit tested).

### Thread pool

`Pool` is a fixed set of worker threads (CPU count, at most 4) fed by a channel.
`pool.run(work, cancel) -> impl Future<Output = Result<T>>` queues `work: FnOnce() -> Result<T> +
Send + 'static` and resolves on the main context with the result or the error. Cancelling resolves
at once with a cancelled error; work already running can't be interrupted, so it finishes and its
result is dropped. JS reaches the pool only through host functions that use it; config code doesn't
schedule pool work itself. The rules in [Threads, and avoiding deadlock](#threads-and-avoiding-deadlock)
apply.

### Calls that end with their owner

Each JS owner has a cancel token, a bridge handle for a `gio::Cancellable`, made on first use and
cancelled when the owner is disposed or cleared (an effect's next run). Every `bar.*` call that
waits goes through one JS helper, `abortable(start)`, which passes the current owner's token to the
host call and rejects with an `AbortError` as soon as the owner goes, without waiting for Rust; a
cancelled host call becomes an `AbortError` too (#90). A failed operation whose outcome matters
rejects with an error made by `HostError::action_failed(service, action, reason)`, which keeps a
cancellation as it is.

### Tests per layer

| Layer | How | Where it runs |
| --- | --- | --- |
| Rust logic (output matching, feeds and linger, setters, IPC framing, the bridge's tables and queue) | `#[cfg(test)]` modules beside the code, with fakes from `src/testing/`; timing through a fake clock where linger and debouncing matter | `cargo test`, CI build job |
| Compositor backends | Recorded IPC exchanges (Hyprland, Niri, Sway) replayed by a fake socket server | `cargo test` |
| D-Bus services | `python-dbusmock` templates (NetworkManager, UPower, BlueZ, logind, power-profiles) on a private bus from `dbus-run-session`. The tray runs its real host and watcher against a fake app exported in the test, on a private `dbus-daemon` (`testing::PrivateBus`) | `cargo test`, CI build job |
| JS layer (reactivity, owners, wrappers, config validation) | JS test modules in `tests/js/`, run through `JsEngine` by the hidden `lunebar --test <file>` entry, which boots the runtime without bars; `tests/js.rs` runs each | `cargo test`; widget tests skip without a display and run in headless Sway in CI (`tools/bench/run.sh cargo test --test js`) |
| Whole bar | Shell scripts in `tests/smoke/`: start the bar, check the layer surface's exclusive zone through Sway IPC, hotplug outputs (`swaymsg create_output`, `output ... unplug`), reload, then `grim` screenshots (#61) | CI smoke job on headless Sway |
| Memory safety and leaks | The test suite under AddressSanitizer and LeakSanitizer (nightly `-Zsanitizer=address`); tests check freeing with `glib::WeakRef`/`rc::Weak` and the bridge's live counts | CI sanitizers job |
| Leaks in the running bar | `tests/perf/churn.sh`: plug and unplug an output 60 times, and reload the config 60 times, after a warm-up; fails if PSS grows more than 2 MiB | CI smoke job |
| Performance | `tests/perf/budget.sh`: startup to the exclusive zone, idle PSS and CPU against fixed budgets, as tripwires for gross regressions | CI smoke job |

**Fakes live in `src/testing/`.** Every seam Lunebar introduces (a trait Rust code calls through:
the bar factory, backends, daemon proxies, the clock) gets its fake there, with the shared helpers
(running the main context until a condition holds, capturing the log), so a new test starts from
ready-made pieces instead of its own stubs. Code that needs a display or a compositor is reached
through such a seam, so the logic behind it is unit tested and only the thin GTK side is left to
the smoke tests.

The test entry runs inside the real binary, so JS tests exercise the embedded modules exactly as
shipped.
