# Architecture

## Decisions

- One Rust process, one GTK main loop, one embedded QuickJS-ng runtime per config generation.
- Services and compositor backends are Rust objects on the main loop, talking to daemons through
  `gio`'s async APIs, driven with `glib::MainContext::spawn_local`: no second executor.
- JS reaches Rust only through host functions that take and return plain values; Rust reaches JS
  only through one `dispatch(id, kind, payload)` function. No `gi://`: GTK and GLib aren't visible
  to JS, and there is no sandbox beyond that.
- Everything a runtime starts is a `u32` handle in the bridge's table, freed by its owner.
- A config change rebuilds the runtime in process; a failed load keeps the running one.
- Blocking work goes to a small thread pool; the main thread never waits on it.
- A watchdog thread logs stalls; JS entries over 5 s are interrupted.
- Built-in JS, CSS and themes are embedded with `include_str!` (a table `build.rs` generates from
  `js/` and `data/`); icons are a GResource. A release is one executable plus GTK4, GLib and
  gtk4-layer-shell.

```mermaid
flowchart TB
  cfg["init.js<br/><small>layout, options, custom widgets and services</small>"]
  css["style.css + theme<br/><small>classes, states, palette</small>"]
  rt["JS runtime<br/><small>QuickJS-ng: reactivity, timers, I/O;<br/>built-in widgets</small>"]
  svc["Services<br/><small>Rust, async on the GLib loop</small>"]
  cmp["Compositor backends<br/><small>Hyprland, Niri, Sway, generic</small>"]
  wd["Widgets and dropdowns"]
  gtk["GTK4 windows<br/><small>layer-shell, one bar per output</small>"]
  cfg --> rt
  svc -- "plain values, through the bridge" --> rt
  cmp --> svc
  rt --> wd --> gtk
  css --> gtk
```

## Threads, and avoiding deadlock

JS runs on the main thread only, with no locks. Other threads: the pool (image decoding, `pick`,
large reads) and the watchdog. Subprocesses that only wait (ddcutil) are async `GSubprocess`es with
a timeout, not pool jobs. Rules:

- The main thread never waits on a worker: no joins, blocking receives or locks held while waiting.
- Pool tasks never wait on each other; each is one self-contained job.
- Only the main thread touches what JS can see. Enforced by types: the bridge, GTK objects and
  services are `!Send`; pool work is `Send + 'static` and only returns a value (keep it small).
- No synchronous D-Bus: a call needing the bar itself to answer (its own StatusNotifierWatcher)
  would block until GIO's 25 s timeout.
- No nested main loops.
- Everything that waits has a timeout (`bar.http`, D-Bus, WebSocket requests, the Wayland registry
  probe: 5 s, then the backend counts as missing).
- Waits end with their owner, too: a host call passes the owner's `gio::Cancellable` to
  `io::within(limit, cancel, operation, message)`, which ends the wait at the limit or when the
  owner's token is cancelled. Dropping the operation cancels the GIO call; the token itself is
  never cancelled by a timeout. `Stream::connect` and a WebSocket (`websocket::CONNECT_TIMEOUT`)
  each wait 10 s. Service methods (`Service::call_async`) take no token: the bridge drops their
  future with the owner, which cancels the D-Bus call.
- A promise only helps if the work is really off the main loop.

## Keeping the main loop responsive

- Lunebar's API never waits synchronously: a host call returns at once or returns a Promise.
- Large data stays in Rust: services push the fields widgets read, and `pick` reduces large
  results on the pool.
- Service updates land in one reactive flush per batch, so a burst causes one redraw.
- The watchdog and the 5 s interrupt are in [diagnostics.md](diagnostics.md#slow-callbacks-and-the-watchdog).

## Reload and errors

Config files are watched (debounced 150 ms; editors save by rename). On a change:

1. A new runtime with its own bridge loads the config and builds each bar's content off-window.
2. If loading fails (syntax error, exception, invalid value, 10 s timeout on the default export),
   the new runtime is dropped and the running bar stays, with the error shown. Loading is the check.
3. Otherwise the bars swap content. A bar whose window options (output, layer, position, size) are
   unchanged keeps its window, so its exclusive zone never drops. Then the old runtime shuts down:
   `dispatch` dropped, handles freed, then the runtime.

Services outlive runtimes: their feeds linger and the new runtime acquires them again without
reconnecting. JS state doesn't cross a reload; `bar.persist` values do ([api.md](api.md#saved-state)).

**Reload state.** `app/reload.rs`'s `ReloadState` holds the runtimes, with no GTK so its
transitions are unit-tested: `Starting` (the compositor is starting; none yet), `Running { active }`
and `Reloading { active, pending }`. `Starting` becomes `Running` as the first runtime starts, once
the compositor's capabilities are known. A reload requested while `Starting` is a no-op, as the
first runtime reads the config as it is by then; a `msg reload` waiting then is answered when that
runtime has loaded (or failed) and placed its bars. A reload while one is `Reloading` shuts the
stale pending runtime down and starts a new one: there is never more than one. Accepting shuts the
old active runtime down before the new one fills the windows; rejecting shuts the failed one down
once its own JS has returned. A runtime that can't start at all (no engine) at startup quits the
bar. Waiters (`msg reload`, and `bar`/dropdown commands that must see the new bars) all use
`App::after_reload`/`reload_done`. Host functions that change the bars (`set_bars`, `set_content`)
are registered with `on_active`: a pending runtime's calls are ignored until it's accepted.
Placements are keyed: a key wanted twice gets one window (the first), and a window replacing
another under its key discards it.

| Case | Behavior |
| --- | --- |
| Config error at startup | Run the built-in default config and show the error |
| Config edited into a broken state | Keep the running runtime and show the error |
| CSS error | Parse into a new provider; keep the old one on errors |
| Error in a callback | Logged; the widget gets `.error` |
| JS entry over 5 s | Interrupted with an uncatchable error |

Errors show in `w.errors` ([diagnostics.md](diagnostics.md#the-error-widget)). The process restarts
only on `lunebar --replace`.

## Dependencies

Prefer gtk-rs and thin `gio` D-Bus proxies; write a small binding only when no maintained crate
exists. LGPL libraries may be linked dynamically, MIT code reused with attribution, GPL code only
read. The gtk-rs crates and `gtk4-layer-shell` move in lockstep: pin one gtk-rs release.

| Area | Choice |
| --- | --- |
| UI | `gtk4`, `gtk4-layer-shell` (linked dynamically) |
| Scripting | QuickJS-ng via `rquickjs`, behind `JsEngine` |
| Reactivity | alien-signals, vendored unchanged in `js/lunebar/vendor/alien-signals/`; `vendor.yml` opens an issue on new releases |
| D-Bus (NetworkManager, UPower, logind, BlueZ, MPRIS, power profiles) | `gio::DBusProxy`, async |
| `bar.dbus` | The same `gio` proxies, `DBusObjectManagerClient` for trees; introspection XML read with `quick-xml` for argument types, which gio's Rust API doesn't expose |
| Tray | Own SNI host and watcher over `gio` D-Bus |
| Audio | libpulse on its GLib main loop (`libpulse-binding`, `libpulse-glib-binding`); serves PipeWire and PulseAudio |
| Compositor IPC | Own clients over `gio` sockets, `serde_json` |
| Generic protocols | `wayland-client` on GDK's connection (`gdk4-wayland`) |
| HTTP, WebSocket | libsoup 3 (`soup3`) on the main context, with its cache |
| Secrets | libsecret (`libsecret`), over the same GLib D-Bus |

**One way to D-Bus.** Everything on a bus is to go through `src/dbus/`. A backend names its bus as a
`dbus::Bus` (`System`, `Session`, or `Given(connection)` for a private bus in tests and
`lunebar --test`), connected within 5 s. `dbus::proxy` makes a proxy within 5 s and until the
owner's cancel, never auto-starting (`proxy_on` takes a connection, more flags and a limit, for
`bar.dbus`). A `dbus::WatchedProxy` owns its signal handlers and a `dbus::ProxySet` follows one
interface on a changing set of paths, abandoning proxies still being made when a path goes, so
no backend needs a generation counter for late callbacks. Calls without a proxy are
`dbus::call` and `dbus::call_interactive` (polkit may ask first), on a `dbus::Object` (name,
path, interface); `dbus::call_on` calls the object a proxy stands for, and `dbus::call_starting`
may start the daemon (GeoClue, the one service the bar may start). `ProxySet`'s `Hook` gets each new
`WatchedProxy` and returns it with its own handlers added. The backends take their `Bus` in their
constructor (`app` wires `Bus::System` or `Bus::Session`). What a backend is still making or reading
is a task it owns and aborts, so a proxy's callbacks and replies need no generation counter.

**What a backend holds while followed is a `Session`.** A backend that connects in the background
keeps its persistent state (the snapshot, its listener, options) in the struct and everything that
exists only while followed in `active: RefCell<Option<Session>>`: its proxies, timers, subscriptions
and a `guard::Tasks` for what it is making or reading, and a `ReadyGate` when it has requests to
hold back. `follow(true)` puts a new `Session` there and `follow(false)` takes it, so dropping it
tears everything down at once: the tasks are aborted, the calls they made cancelled, the gate's
waiting requests failed. A task that outlives its session holds a `Weak` to it, which no longer
upgrades; a reply meant for an older start cannot land, and no backend counts starts. Power,
MPRIS, UPower, location, brightness and NetworkManager work this way. Audio has no session of its
own to drop: libpulse's callbacks cannot be aborted, so each connection hands them a `Link`, a
`Weak` token that stops being the current connection once another replaces it.

**Why libsoup over reqwest.** One library gives HTTP, a WebSocket client and an HTTP cache, all
canceled with a `gio::Cancellable` on the main context. reqwest needs tokio on its own threads,
tokio-tungstenite and a cache layer, plus channels back to the main context. oo7 for secrets was
passed over for the same reason, and because it brings a second D-Bus stack (zbus).
| `pick` | `jaq` on the pool |
| CLI | `clap` (derive) |
| Desktop entries, icons | `gio_unix::DesktopAppInfo`, GTK's `IconTheme`, `glib-build-tools` for the GResource |
| Files, time | `gio::FileMonitor`, `glib::DateTime` (GLib strftime) |

## Source layout

One crate: `src/lib.rs` is everything but the CLI; `src/main.rs` parses the command line and calls
it. The JS API is the host functions plus `js/lunebar/`; adding a host function is an API decision.

```
build.rs        Embedded JS/CSS table; data/icons into a GResource
src/
  main.rs, cli.rs   CLI dispatch and parsing
  app/          Runtimes and reload, bar windows per output, CSS providers and themes
  log/          The `log` logger, filter and GLib writer
  engine/       JsEngine, plain values, module loader, QuickJS-ng; the only user of rquickjs
  bridge/       One runtime: handle table, deliveries, host functions behind bar.* and w.*
  io/           Engine-free runtime I/O: the worker pool, line streams and child processes, `within`
  host/         Work behind the host functions, testable without a runtime: pick, files, http, D-Bus
  services/     Service core, Backed, Feeds, Setter; one module per service
  source/       Source, what every service backend is; Notifier, State, ReadyGate, FakeSource
  audio/ battery/ power/ network/   Each service's Backend trait, D-Bus or libpulse backend, fake
  dbus/         Bus, proxies (WatchedProxy, ProxySet), calls, name watches: never auto-start, 5 s
  compositor/   The compositor service, Backend trait, Caps; hyprland/ niri/ sway/ generic/
  wayland/      Protocols GTK doesn't bind, on GDK's connection
  widgets/      Lunebar's own GTK widgets (w.graph)
  icons/        Embedded set, config overrides, glyphs, installed-apps index
  ipc/          Socket, protocol, server, lock and --replace, `lunebar msg` client
  watchdog.rs   Stall logging and the interrupt deadline
  testing/      Fakes and shared test helpers (test builds only)
  fakes/        Fakes `lunebar --test` also uses: a private D-Bus, a local HTTP server
js/             Embedded; imported as lunebar:/<path>
  lunebar/      The JS layer (`import { w, svc } from 'lunebar'`); host.js is the JS half of the bridge
  widgets/      Built-in widgets and their dropdowns
  default/      The default config
data/           base.css, themes, icons (written by tools/icons/vendor.sh)
tests/          js.rs and js/ (JS tests), smoke/ and perf/ (headless Sway)
types/          Declarations for tsc; lunebar.d.ts is generated (tools/types/)
```

## The JS engine

`src/engine/` is the only code that knows QuickJS-ng, so swapping engines touches one module:

```rust
pub trait JsEngine {
    fn new(loader: ModuleLoader, host: &HostTable) -> Result<Self, JsError> where Self: Sized;
    fn import(&self, specifier: &str) -> Result<(), JsError>;      // drains jobs
    fn dispatch(&self, id: u32, kind: &str, payload: Value) -> Result<(), JsError>;
    fn set_deadline(&self, deadline: Option<Instant>);             // uncatchable error past it
    fn memory(&self) -> MemoryUsage;
    fn shutdown(&mut self);                                        // frees dispatch
}
```

- `Value` is a plain value (`Null`, `Bool`, `Int`, `Float`, `String`, `Array`, `Object`); host
  functions never see engine handles. The JS layer uses standard ES2023 only.
- `JsError` carries message, stack and the top frame's `file:line`.
- The engine installs only `__host` and a promise rejection tracker. `setTimeout`/`setInterval`
  (`host.js`) and `console` (`console.js`) are JS on host functions; `host.js` deletes `__host`.
- Promise jobs drain at the end of every entry, so a frame never shows a half-applied update.

**Modules.** Built-ins are `lunebar:/<path>`; the bare `lunebar` maps to the layer. Config files
are absolute paths; relative specifiers resolve against the importer. The loader records every
file it loads: that list is what reload watches.

## The bridge

`src/bridge/` connects one runtime to GTK and the services. Widgets, handlers, timers, cancel
tokens and pending calls live in Rust tables keyed by `u32`; JS keeps callbacks in its own `Map`.
GTK closures capture only ids and a `Weak<Bridge>`, so there are no cross-heap cycles; a leak can
only be an unfreed handle, which `handle_counts` shows.

- **Host functions:** `fn(&Bridge, Args) -> Result<Value, HostError>`, registered by name. Only
  `js/lunebar/host.js` calls them. One that reports later is one of three kinds, each registered
  through one function in `bridge/calls.rs` that takes the trailing `token, callback` off the
  arguments, and called through its match in `host.js`:

  | Kind | Rust | JS | Answer |
  |---|---|---|---|
  | Request (`http`, `pick`, `dbus_call`) | `add_async` | `request(owner, name, ...args)` | `ok` or `err`, once |
  | Opening (`socket`, `dbus_proxy`) | `add_opening` | `open(owner, name, args, on_event)` | `ok` with the handle, or `err` |
  | Subscription (`connect`, `spawn`, `timeout`) | `add_subscription` | `subscribe(owner, name, args, on_event)` | the handle, at once |

  An opening's and a subscription's reports arrive on the same callback through `Events`; one that
  ends (a stream closing, a timer firing) reports `ended` last, the host forgets its handle, and
  `host.js` its callback. JS holds both as a `HostHandle`, closed with its owner or by `close()`,
  which frees the handle and forgets the callback once. Only `host.js` registers and forgets
  callbacks.
- **Declaration:** `js/lunebar/host_functions.d.ts` declares every host function once, by kind
  (`Functions`, `Requests`, `Openings`, `Subscriptions`): its arguments, its result, and the
  events it reports as a union of `[kind, payload]` tuples (`StreamEvent = ['lines', string] |
  ['ended', StreamEnd]`). `host` is typed from it, and `request`, `open` and `subscribe` take a
  name of their kind, its arguments and a handler for its events, so `tsc` checks every call, its
  result, and narrows the payload on `kind` in the handler. D-Bus values and picked output cross
  as JSON text (parsing it in QuickJS is cheaper than building large trees through the engine),
  declared as `JsonText<T>`, which tsc doesn't take as a string: `host.js`'s `parse_json` reads
  it, so a missing parse is a type error. A Rust test (`app/host.rs`) checks the declared names
  against those registered (the bridge's, the tests', the app's and the engine's own), so adding
  or renaming a host function means declaring it.
- **Errors:** a `HostError`'s kind is the JS error's class. A wrong argument (`Invalid`, a
  `TypeError`) is prefixed with the host function's name where the engine throws it, so handlers
  don't write it; a wrong use of a service or API by the config (`Usage`, also a `TypeError`) and
  a failure (`Error`) say what failed themselves. The engine throws a real `TypeError`; `host.js`
  gives an `err` answer its class (`AbortError`, `PickError`, `TypeError`), so `instanceof` works
  on everything the host sends.
- **Re-entry:** GTK emits some signals synchronously inside a call (`set_text`, `emit_clicked`).
  A delivery that arrives while JS runs is queued, and the host-call wrapper runs the queue before
  every host call returns.
- **Entry** (`enter`): run the call, drain jobs, run queued deliveries, repeat until both are empty
  (`settle`). An `EnterGuard` marks the host as running and starts the 5 s clock, and undoes both
  when dropped, so a panic can't leave the next entry queueing its deliveries forever.
- **Engine access:** the bridge keeps its engine as `Option<Rc<Engine>>` and clones the `Rc` out
  to import or dispatch, so no `RefCell` borrow is held while JS runs: JS may call `shutdown`
  (a config that exits) or trigger a delivery from inside a host call. The engine is dropped when
  the last entry on it returns.
- **Shutdown:** drop `dispatch` and the queued deliveries, so freeing widgets reaches no JS, then
  free every handle, then drop the runtime. `Drop for Bridge` does the same, so a bridge dropped
  without it (a failed start, an early return) still frees its handles. The engine owns the host
  functions once it has installed them (`Host::take_functions`), so what they capture drops with
  the engine, not with the bridge. A handle owns its resource (`Handle { kind, resource }`), and
  each resource stops when dropped (`bridge/guards.rs`: a timer removes its source, a widget leaves
  its parent, a token cancels), so freeing a handle, shutting down, and an opening whose owner is
  canceled as it opens are all just dropping it. Engine errors (`HostError`) know nothing of GLib
  or services; their constructors live in `host/error.rs` and `services/error.rs`.
- **Owners:** `free(id)` stops any kind of handle. The JS owner tree frees what it made when
  disposed ([api.md](api.md#ownership)).

### Widgets through the bridge

Each primitive is one `gtk::Widget`. A few generic host functions cover them all: `widget(type)`,
`set`/`get` (a GObject property by name, converting by its type: enums by nick, files from paths,
widgets from handles), `classes`, `place`/`remove`, and `connect` (`clicked`, `click`, `scroll`,
`hover`, `notify::<prop>`). `js/lunebar/widgets/widget.js` wraps them; primitives are JS on top.
Common props are applied by one JS function for every primitive and the bar's own options.

### Boot and bars

`Application` creates a runtime and imports `lunebar:/lunebar/boot.js`; Rust never waits on JS.
Boot imports `init.js`, awaits the default export (10 s), validates it (falling back to
`js/default/init.js` at startup), turns bars into plain specs (`js/lunebar/bars.js`), sets styles,
and registers `place_bars`. Then:

- Rust sends `outputs` (`{ connector, make, model, description }` each) at start and on hotplug;
  JS answers `set_bars` with one placement per output and matching bar.
- `app/windows.rs` plans windows (pure): unchanged stay, changed are replaced, the rest go.
- Rust sends `build` per window without content and `unbuild` before a window goes; JS builds a
  `GtkCenterBox` (`box.left/.center/.right`) under a mount owner, or disposes it.

A reload runtime may only report how loading went until it is accepted.

## Compositor backends

`svc.compositor` is the same whatever the compositor; a `Backend` trait fills it.

- `Compositor::start` probes the Wayland globals once, on a queue of its own, and hands every
  backend the connection, the registry and GDK's display. A backend's `start` connects, takes the
  first snapshot and returns the capabilities of its own (IPC); the capabilities the globals give
  any backend (`blur`, `window_capture`, `stay_awake`, `caps::from_wayland_globals`) are added
  after. Within 5 s, before the config runs.
- `Backend::run` is required and returns an error for a command it can't start (no socket, no
  request for it); one that fails later is logged. A capability is only reported if the backend
  runs its commands.
- Hyprland and Sway share `compositor::refetch`: events that apply in place publish at once, the
  rest fetch a snapshot, one fetch at a time. An event during a fetch, in place or not, fetches
  once more after it, since the fetch began before it.
- Each backend's event queue runs from a GLib source on GDK's connection that reads only in
  `dispatch` (reading between GDK's `prepare` and `check` would block the loop).
- A backend publishes each snapshot whole (`Items::publish(Lists)`: workspaces, windows, keyboard
  layouts, mode, overview), so a reader never sees lists from two snapshots. What a backend can't
  fill stays at its default.
- Items update in place by `id`, so JS keeps their identity.
- Commands are one `Command` enum, each naming its capability; a missing one errors without
  reaching the backend.
- Selection: `LUNEBAR_BACKEND`, else `HYPRLAND_INSTANCE_SIGNATURE`, `NIRI_SOCKET`, `SWAYSOCK`, else
  generic. A backend that fails to start falls back to generic with one warning.
- `Caps` goes to JS as a frozen object of booleans, after `LUNEBAR_CAPS` is applied.

## Service base

Built-in services share one core implementing [the lifecycle](services.md#lifecycle):

- One instance per process, made on first access, kept across reloads.
- **A field table** per service: fields (name, type, feed, writable), items' fields, methods, async
  methods, events. The JS wrapper reads it; `svc.js`'s typedefs are tested against it.
- **Feeds** with `acquire`/`release`, linger timers, "connected while any feed runs". A lease is a
  bridge handle, so a runtime that shuts down releases its feeds.
- **Changes are pushed** per snapshot as `{ lists, values }`: list changes (`add`, `update`,
  `remove` by `id`, new `order`) then changed values. The core diffs against what it last
  published. Items are matched by `id` (a string or a whole number) without cloning, from a hash
  index once a list passes eight items; the first of equal ids wins. JS applies lists first, in
  one reactive batch. Until the first snapshot the values
  are neutral and JS holds the fields pending; the first publish is always sent, and settles the
  fields it didn't change to their neutral values. `Backed` publishes on the backend's first
  change, not when it's made.
- **Backends** are a `Source` (`listen`, `follow`, `snapshot`) that each domain's `Backend`
  extends with its requests. `Backed` holds one: it follows the service's feeds on it, republishes
  each snapshot, and stops the old one when a test swaps in a fake. The fakes are a `FakeSource`
  (compiled always, for `lunebar --test`) plus how each request changes the snapshot.
  - `source::State<S>` holds a snapshot and its listener: a change equal to the snapshot notifies
    no one. `follow` runs inside a reader's lease, so a backend changes its state inside
    `state.deferring(..)` there: the change is read at once, and the listener is told once from the
    main loop, never in the middle of the reader's computation.
  - `source::ReadyGate` is where a request made before a backend's connection is ready waits: it
    goes through when the gate opens, and fails when its time is up or the gate closes (a
    `Session`'s gate closes when it is dropped). `fail(reason)` is for a connection that is not
    coming: the waiting requests fail, and so do later ones at once, until the gate opens, rather
    than each waiting out its time. One gate type serves power, MPRIS (open once the players
    present at the start are known), audio and NetworkManager.
  - A service that must stay a host or a client for its apps holds a feed for good (`svc.tray`'s
    `tray`, media's `players`), so its backend follows from the first access. The tray has no
    other feed, so its `Follow` is a `bool`.
- A backend that rebuilds a model from many objects (NetworkManager) queues one rebuild on an
  idle per burst of changes, not one per property signal; it also keeps `follow` from publishing
  inside a reader's lease.
- `hold(intent)` returns a `Hold` released on drop.
- A `Setter` coalesces writes: one in flight, newest waiting, equal values dropped. A sender
  returns a `source::Write` (`LocalBoxFuture<Result<(), String>>`), which every backend's write
  is, with a reason a person can read; the setter logs a refusal once, under the service's name
  with the key, and a write already sent goes through even if the service is dropped. A write is
  the future itself: it waits at the backend's gate, then makes its call, and ends by its own
  timeout (the D-Bus call timeout, ddcutil's, or the audio request timeout). Writes made outside
  the setter (a method call) run through `setter::spawn_logged`.
- Options come from `services.<name>` when the config loads; unknown keys fail the config.
- Async methods run in `Service::call_async`; failures use `HostError::action_failed`.

## Thread pool

`Pool`: CPU-count workers, at most 4. `pool.run(work, cancel)` resolves on the main context.
Cancelling resolves at once; running work finishes and its result is dropped. Config code reaches
the pool only through host functions.

## Calls that end with their owner

Each JS owner has a cancel token (a bridge handle for a `gio::Cancellable`), made on first use by
`host.request` or `host.open` only, and canceled when the owner is disposed or an effect re-runs.
Every waiting `bar.*` call is a host `request` or `open` under its owner, which passes the token and
rejects with `AbortError` as soon as the owner goes; `owner.race(promise)` does the same for waits
that aren't host calls, without allocating a token. An owner made under a disposed one is born
disposed. `owner.provide(key, value)` and `owner.context(key)` pass values down the owner tree
(`bar.all` makes child owners), as `X-Poll-Interval` reaches its poll.

A poll is an `AsyncDerive` (itself a `Source`) holding a `Schedule` (js/lunebar/schedule.js), not
a subclass: the schedule owns the interval, the timer and the catch-up after suspend, and the
derive calls its hooks (`start`, `begin_run`, `end_run`, `stop`) around the runs it already has.

On the Rust side a GLib id an object holds is a guard field, so dropping the object cleans it up:
`guard::Timer` (timeouts), `guard::Handlers` (signal handlers), `guard::Task` and `guard::Tasks`
(a task, or the set an owner runs: dropping aborts them and cancels the calls they made; an ended
task frees its own entry), `dbus::WatchedProxy` (a proxy's handlers), `dbus::ProxySet` (proxies and the tasks still making them), `dbus::NameWatch` and
`dbus::NameOwner` (bus names). The bridge's handle table releases its own entries.

## Tests

| Layer | How |
| --- | --- |
| Rust logic | `#[cfg(test)]` beside the code, fakes from `src/testing/` and `src/fakes/`, a fake clock for timing |
| Compositor backends | Recorded IPC replayed by a fake socket server |
| D-Bus services | `python-dbusmock` on a private bus; the `dbus` primitives and the tray against `fakes::bus::PrivateBus`, passed as `dbus::Bus::Given` |
| JS layer | `tests/js/` through `lunebar --test <file>`, which boots the runtime without bars |
| Whole bar | `tests/smoke/` in headless Sway: exclusive zone, hotplug, reload, IPC |
| CSS | `tests/smoke/screenshots.sh`: each config in `tests/smoke/screenshots/` captured with `grim` and compared with its reference image (below) |
| Leaks | ASan/LSan job; tests check freeing with weak refs and `handle_counts`; `tests/perf/churn.sh` (60 hotplugs and reloads, PSS growth under 2 MiB) |
| Performance | `tests/perf/budget.sh`: startup, idle PSS and CPU against fixed budgets |

CI runs only headless Sway, with the Sway backend and the generic one; Hyprland and Niri backends
are tested locally (neither runs well on a GPU-less runner). Every seam (backends, proxies, clock, bar factory) has
its fake in `src/testing/`, so logic behind a display is unit tested and only thin GTK code is
left to the smoke tests.

**Screenshot tests** draw fixed values only (no clock, sources stand in for services), with the
cairo renderer, no animations, DejaVu Sans from `settings.ini` and no settings portal, so a run
draws the same pixels. The references are CI's captures: a test fails past 100 pixels whose color
moved more than 10%, and the failed job keeps its captures and change masks in the `screenshots`
artifact, for `tools/ci/screenshots.sh` to copy over.

**Memory baseline:** 23 MiB PSS idle in headless Sway (cairo renderer); GTK is the floor.
Re-measure live (#64).
