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
| Reactivity (signals, derives, effects) | alien-signals 3.2.1 (MIT) | Vendored unchanged in `js/lunebar/vendor/alien-signals/` with its licence; Lunebar's layer on top ([api.md](api.md#reactivity), #127). A weekly workflow (`vendor.yml`) opens an issue when npm has a newer release |
| D-Bus: NetworkManager, UPower, power profiles, MPRIS, logind, BlueZ | GIO D-Bus proxies from `[DBus]` interfaces | Typed proxies with cached properties; libnm and upower-glib are alternatives |
| Tray (StatusNotifierItem + dbusmenu) | Own SNI host over GIO D-Bus | Astal's Tray library (LGPL) as a reference or a dependency |
| Audio | WirePlumber (`libwireplumber`, GObject) or libpulse with its GLib main loop | Both reachable from Vala; choose in the audio issue |
| Niri, Sway, Hyprland IPC | Own clients over GIO sockets | JSON via json-glib, or yyjson through a small binding where speed matters |
| Generic protocols (ext-workspace, foreign-toplevel) | `wayland-client` + `wayland-scanner` C code on GDK's connection | Needs a small `.vapi`; not reachable from JS, one reason services are Vala |
| HTTP, WebSocket | libsoup 3 | Async with `yield` in Vala, Promises in JS |
| `pick` (reducing large results) | libjq (MIT) | jq programs run on the thread pool, one `jq_state` per job ([api.md](api.md#reducing-large-results), #117) |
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

## Source layout and internals

Settled in #87; the skeleton is built in #88.

**One executable, one namespace.** All Vala code is in the `Lunebar` namespace and compiles into a
static library, `lunebar-core`, linked whole into the `lunebar` executable with
`-Wl,--export-dynamic`. valac writes `Lunebar-1.0.gir` from it, `gi-compile-repository` turns that
into the typelib, and the typelib goes into the binary's GResources. The GIR names no shared
library, so GJS resolves the typelib's symbols in the running executable, as the embed spike does
(`spikes/gjs/embed`). Tests link the same static library. A separate `liblunebar.so` would only add
an install path and a version to keep in step; nothing outside the binary loads it.

**`public` is the JS API.** Only `public` symbols reach the GIR, and so JS and the `.d.ts`
([config.md](config.md#javascript-not-typescript-editor-support)). Everything else is `internal`: compositor backends,
Wayland protocol bindings, the IPC server, the watchdog, CSS provider layers. Making a class public
is an API decision, reviewed as one. `main.vala` and the tests are compiled apart from
`lunebar-core` and see only its public symbols, so what they need beyond the API is `public` with
`[GIR (visible = false)]`: valac then marks it `introspectable="0"`, and neither GJS nor the
`.d.ts` show it (the bar manager, `Bars`, is the first).

```
meson.build
src/
  main.vala                CLI dispatch: run the bar, check, init, secret, msg (ipc.md)
  core/                    Application, bars per output and output matching (#21), config
                           loading and restart (#28), CSS providers (#27), persist, watchdog
  log/                     Log, bound LogSource loggers, the filter and the GLib writer
                           (diagnostics.md, "The log")
  runtime/                 The GjsContext, typelib loading, module resolution, owner bookkeeping
                           shared with JS (#89, #91)
  api/                     Public utilities behind bar.*: Http, WebSocket, DBus, Process, Watch,
                           Secret, Pool, Pick (#29, #90, #94, #117)
  services/                Service and Feed base classes; one file or folder per service (#39–#47)
  compositor/              The public Compositor service and its item classes; internal Backend
                           and Caps; hyprland/, niri/, sway/, generic/ (#30, #34, #96, #97)
  wayland/                 wayland-scanner output and .vapi glue for the protocols GTK doesn't
                           bind: ext-workspace, foreign-toplevel, ext-background-effect
  ipc/                     Socket server, flock, `lunebar msg` client (#32)
js/                        Embedded under resource:///dev/lunebar/js/
  lunebar/                 The JS layer: `import { w, svc } from 'lunebar'`, reactivity, w.*,
                           service wrappers, bar.service
    vendor/                Third-party JS, unchanged: alien-signals
  widgets/                 Built-in widgets and their default dropdowns
  default/                 The default config (init.js)
data/
  lunebar.gresource.xml    JS, base CSS, icons, the typelib
  style/                   base.css (theming.md)
  themes/                  Built-in themes; default/theme.css is the palette under every theme
  icons/                   The curated MDI and Octicons SVGs (icons.md)
protocols/                 Wayland protocol XML, vendored
vapi/                      Bindings Lunebar writes (libgjs, girepository, the protocols)
tests/
  unit/                    Vala tests (GLib.Test), one executable per area
  support/                 Fakes and helpers every unit test links (lunebar-testing)
  js/                      JS tests, run by the test runner below
  smoke/                   Shell scripts run inside headless Sway (tools/bench/run.sh), their
                           helpers (lib.sh) and bar-host, which runs bars from argument specs
  perf/                    Leak and budget scripts, also inside headless Sway
types/                     Generated .d.ts, checked in (#95)
```

JS sits at the top level, not under `src/`, so Biome and the `.d.ts` build see one tree and the
GResource paths mirror the source paths.

**Compositor backends.** `Lunebar.Compositor` (`svc.compositor`) is the public service: its
properties, list models and item classes (`CompositorOutput`, `Workspace`, `Window`) are the same
whatever the compositor. Behind it, an internal abstract class `Backend` fills them:

- `async start(Compositor target) throws Error` connects, takes the first snapshot and returns the
  `Caps`. It finishes before the config runs ([capabilities.md](capabilities.md#decisions)).
- Backends update the item objects in place and add or remove them through the compositor's list
  stores; they never replace an item that still exists, so JS wrappers keep their identity.
- Commands (`focus_workspace`, `move_to`, `power_off_monitors`, ...) are virtual methods with a
  default that throws the missing-capability error; a backend overrides what it supports, and the
  compositor checks `caps` before calling.
- Selection: `LUNEBAR_BACKEND` if set, else `HYPRLAND_INSTANCE_SIGNATURE`, `NIRI_SOCKET`,
  `SWAYSOCK` in that order, else generic. A named backend that fails to start falls back to generic
  with one warning.

`Caps` is a public GObject of read-only boolean properties, one per capability, so JS reads it
through properties (the GJS rule in [language.md](language.md)); the JS layer freezes it into
`bar.caps`. `LUNEBAR_CAPS` is applied to it before the config runs. Backends are internal and
written in Vala only, so no JS ever implements a vfunc Lunebar calls.

**The JS runtime** (#89). JS drives; Vala starts it and reacts. `Engine` (internal to Vala) owns
the one `GjsContext`: it registers the JS layer under the bare name `lunebar` with
`gjs_context_register_module` (GJS looks a specifier up in its registry before resolving it, so
`import { w } from 'lunebar'` works from any file), evaluates `js/lunebar/boot.js` and returns;
nothing in Vala waits on JS. Boot is the program: it imports `$config_dir/init.js` by its
`file://` URI, so the config's relative imports resolve against its folder, awaits the default
export (a Promise of one is fine; 10 s limit) and validates it. A missing `init.js`, an error or
an invalid config falls back to `js/default/init.js`, with errors logged at their file and line
under the source `config`. Boot then acts through `Lunebar.Runtime`, a passive public object:
it sets `config_uri` and calls `place_bars` with one `BarSpec` per bar (#122, `js/lunebar/bars.js`:
options checked and set as properties, `output` as an `OutputMatch`; a bad value is a config error
with its path, so the default runs). `main.vala` creates the `Application` before the engine and
connects `bars_placed` to it, so bars appear once boot has run, from the main loop. The check's
exit status (#28) goes the same way, JS calling Vala. `Runtime` carries `config_dir` and the files to watch. It is kept apart
from `Engine`: JS holds the runtime, so if it owned the context the two would keep each other
alive.

**Which files the config loaded** (for restart on change, #28). GJS has no load event and keeps
its module registry out of reach, so `src/runtime/module_hook.cpp` chains SpiderMonkey's module
resolve hook: it calls GJS's hook, then reports the `uri` GJS's loader keeps in the module's
private value. SpiderMonkey calls that hook for every static import and again when each dynamic
import finishes, so computed `import()` specifiers are caught too; the cost is one call per import.
It is C++ because SpiderMonkey's API is, and it is its own static library so valac never sees
mozjs. Three kinds of file never resolve, so the JS layer tracks them through `Runtime`: `init.js`
itself (always watched), `bar.try_import` paths that don't exist yet, and a module that failed to
compile (named by the error). Rejected: scanning the source for import specifiers (misses computed
imports), interposing `g_file_load_contents` (relies on how GJS reads files, and fails silently if
that changes), and SpiderMonkey's `Debugger` (needs a second compartment GJS doesn't give, and
slows the code it watches). Each GJS move to a new SpiderMonkey release may need the file ported;
that shows as a build error, and the runtime tests catch a change in GJS's module private.

**Components are `Gtk.Widget`s.** There is no Vala `Component` interface. Each primitive is one
GTK widget, and `Gtk.Widget` already carries what components share: CSS classes, name,
visibility, tooltip, sensitivity, packing and event controllers; GTK renders them. A bar is a
`Gtk.ApplicationWindow`, also a widget, so its classes work like any widget's. Placement isn't
shared (a bar has a layer, anchors and an exclusive zone; a widget has a parent), so an interface
over both would be empty or half unimplementable. The two things that are shared live elsewhere:

- **Common props** ([widgets.md](widgets.md): `name`, `class`, `id`, `visible`, `tooltip`, `on_*`,
  `dropdown`) are applied by one JS function that takes any `Gtk.Widget` and binds the reactive
  ones under the mount's owner. Every primitive uses it, and so do the bar's own options.
- **Building per mount** ([api.md](api.md#widget-syntax)): a blueprint is built into widgets with a
  `Mount` context (output, bar, owner). `BarSpec` builds its content from a `BarContent`
  delegate that takes the `Output`; for a config's bars it is a JS function that makes the
  `Mount`, a `GtkCenterBox` of `box.left`/`.center`/`.right` whose children get `.module`, and an
  owner disposed when the content leaves its window. `Bar.discard()` unparents the content
  before destroying the window, so that happens at once and never during a GC (which can't call
  into JS), and `Application.shutdown` discards every bar while the context still runs.

**Service base class.** Built-in services derive from `Lunebar.Service`, which carries the
lifecycle in [services.md](services.md#lifecycle) once:

- `available` (read-only property), `name`, and the singleton pattern: each service has
  `get_default()`.
- Feeds are `Feed` objects the service creates in its constructor with a name, the properties they
  own and `start`/`stop` callbacks. The base class implements `acquire(feed)`, `release(feed)`,
  linger timers, "connected while any feed runs", and `feed_of(property)`, which the JS wrapper
  asks once per property to know which feed to acquire.
- `hold(intent)` returns a `Hold` with `release()`; intents are declared like feeds.
- A `Setter` helper does coalesced writes (one in flight, newest value waiting, equal values
  dropped) for writable properties.
- Options are a per-service GObject (`AudioOptions`) whose properties are the option names; the JS
  layer sets them from `services.<name>` before first access, so unknown keys are found from the
  properties, as config keys are, and the docs list them from the GIR.

The always-on services acquire their own feed at construction. Custom JS services never derive
from `Service`; the JS layer gives Vala services and `bar.service` the same shape.

**Thread pool.** `Lunebar.Pool` wraps one shared `GLib.ThreadPool` (size: CPU count, at most 4).
`async T run<T>(owned PoolFunc<T> work, Cancellable? cancellable)` queues `work`, which must not
touch GObjects JS can see, and resumes the caller on its main context with the result or the error.
Cancelling resumes the caller at once with `IOError.CANCELLED`; work already running can't be
interrupted, so it finishes and its result is dropped. JS reaches it only through the utilities
that use it; config code doesn't schedule pool work itself. The rules in "Threads, and avoiding
deadlock" above apply.

**Calls that end with their owner** (#90). Each JS owner has a `Gio.Cancellable`, made on first use
and cancelled when the owner is disposed or cleared (an effect's next run). Every `bar.*` call that
waits goes through one JS helper, `abortable(start)`, which passes the current owner's cancellable
to the Vala call and rejects with an `AbortError` as soon as the owner goes, without waiting for
Vala; GIO's `CANCELLED` becomes an `AbortError` too. Vala `async` methods of the API are wrapped
into Promise-returning ones (`Gio._promisify`) when the JS layer loads, found by their `_finish`
partners. A failed operation whose outcome matters rejects with `ActionError.FAILED`, made by
`action_failed (service, action, reason)`, which keeps a cancellation as it is.

**Tests per layer.**

| Layer | How | Where it runs |
| --- | --- | --- |
| Vala logic (output matching, feeds and linger, setters, IPC framing, config diagnostics) | `GLib.Test` executables in `tests/unit/`, linking `lunebar-core`; timing through a fake clock where linger and debouncing matter | `meson test`, CI build job |
| Compositor backends | Recorded IPC exchanges (Hyprland, Niri, Sway) replayed by a fake socket server in the unit test | `meson test` |
| D-Bus services | `python-dbusmock` templates (NetworkManager, UPower, BlueZ, logind, power-profiles) on a private bus from `dbus-run-session` | `meson test`, CI build job |
| JS layer (reactivity, owners, wrappers, config validation) | JS test modules in `tests/js/`, run by `lunebar` with a hidden `--test <file>` entry that boots the runtime without bars | `meson test`; GTK-free tests need no display, and widget tests (suite `gtk`) skip without one and run in headless Sway in CI |
| Whole bar | Shell scripts in `tests/smoke/`: start the bar, check the layer surface's exclusive zone through Sway IPC, hotplug outputs (`swaymsg create_output`, `output ... unplug`), reload, then `grim` screenshots (#61) | CI smoke job on headless Sway |
| Memory safety and leaks | The unit suite built with ASan, UBSan and LeakSanitizer (`-Db_sanitize=address,undefined`); unit tests also check with a `WeakRef` that objects are freed | CI sanitizers job |
| Leaks in the running bar | `tests/perf/churn.sh`: plug and unplug an output 60 times after a warm-up; fails if PSS grows more than 2 MiB | CI smoke job |
| Performance | `tests/perf/budget.sh`: startup to the exclusive zone, idle PSS and CPU against fixed budgets, as tripwires for gross regressions | CI smoke job |

**Fakes live in `tests/support/`.** Every seam Lunebar introduces (an interface Vala code calls
through, such as `BarFactory` and `BarHandle`, later backends and daemon proxies) gets its fake
there, built into the `lunebar-testing` library with the shared helpers (`Testing.add` for tests
that throw, `flush`, `wait_until`), so a new unit test starts from ready-made pieces instead of its
own stubs. Code that needs a display or a compositor is reached through such a seam, so the logic
behind it is unit tested and only the thin GTK side is left to the smoke tests.

The test entry runs inside the real binary, so tests exercise the embedded resources and typelib
exactly as shipped.
