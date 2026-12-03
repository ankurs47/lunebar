# Lua API

Everything in the API is reactive, with fine-grained signals: the widget tree is built once, and a changed value updates only the properties that read it. Nothing is rebuilt or diffed, so focus, scroll position and typed text survive updates. Built-in widgets are written against the same API, so custom widgets can do anything a built-in can.

| Area | API (draft) | Notes |
| --- | --- | --- |
| Reactive state | `bar.state(init)`, `s:get/set/update/peek/map`, `bar.derive(fn)`, `bar.effect(fn)`, `bar.on_cleanup(fn)`, `bar.source { init, start }` | Fine-grained signals, as in Solid or Quickshell bindings. Any widget property may be a function; it re-runs only when the signals it read change. Details in [Reactivity](#reactivity) |
| Polling | `bar.poll { every = "5s", fn = ... }` | Runs on the main loop; errors are logged, never crash the bar |
| Concurrency | `bar.all(f, g, ...)`, `bar.race(f, g, ...)` (async) | Run functions as parallel coroutines in the current owner. `all` returns every result (the first error cancels the rest and is raised); `race` returns the first and cancels the others, for timeouts and fallbacks |
| Streams | `bar.watch.file(path)`, `bar.socket(path)`, `bar.process { cmd = ... }` | Line, JSON or message streams; sockets can also send. `process` exists but is never required |
| Network | `bar.http.request { method, url, headers, body/json, timeout }`, `bar.http.get/post/put/patch/delete` (async); `bar.ws { url, json, request_id, on_message, on_close }` | HTTP: timeouts and rate limits by default; conditional requests per URL (`If-None-Match`/`If-Modified-Since`, a `304` returns the cached body) and the server's `X-Poll-Interval` respected by `bar.poll`. WebSocket: reconnects with backoff, keepalive pings, JSON framing, `ws:send(msg)`, async `ws:request(msg)` matched by the `request_id` field; closes with its owner |
| D-Bus | `bar.dbus.system/session:proxy(name, path, iface)`, `:call(method, ...)` (async), `:on(signal, fn)`, `bar.dbus.*:watch_name(name)`, `:objects(name, path)` | Properties are reactive state; signals become events; name owners and ObjectManager trees are signals, so an MPRIS or UPower service can be written in Lua |
| Services | `svc.audio`, `svc.network`, `svc.bluetooth`, `svc.battery`, `svc.power`, `svc.media`, `svc.compositor`, `svc.system`, `svc.brightness`, `svc.tray` | The same objects the built-in widgets use. Custom services are Lua modules of the same shape. Details in [services.md](services.md) |
| Widgets | `w.row`, `w.label`, `w.icon`, `w.image`, `w.button`, `w.slider`, `w.graph`, `w.each`, `w.show` … | Each maps to one GTK widget and takes the common props (`class`, `id`, events). Full list in [widgets.md](widgets.md) |
| Dropdowns | `dropdown = function(dd) ... end` on any widget, or `w.dropdown { content, align, ... }`; `bar.dropdown.open/close/toggle(name)`, `bar.dropdown.current`; `bar.dropdowns.*` (built-in contents) | Content built on each open and disposed on close; one open at a time; click-only until text entries land (#70). Details in [dropdowns.md](dropdowns.md) |
| Actions | `on_click`, `on_scroll`, `on_right_click`; `bar.ipc.on(name, fn)` | IPC lets keybindings open dropdowns |
| Secrets | `bar.secret(name)` | Reads from the keyring or a file; never logged |

Syntax: plain Lua tables and functions, with no build step, so error line numbers point at the user's file and LuaLS type checking works. Signals have a `:map(fn)` method so most dynamic properties need no wrapper function: `w.label { text = player:map(function(p) return p.title end) }`. Fennel and JSX-style preprocessors were rejected (no LuaLS support, errors point at generated code); Fennel users can still `require("fennel")` from their own config.

## Reactivity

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
| `bar.source { init, start }` | A read-only signal whose `start(set)` runs under its own owner while anything subscribes, and is disposed when nothing does. For custom services; see [services.md](services.md#custom-services-in-lua) |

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
started it keeps running across reloads. Actions are methods (`svc.audio:set_volume(v)`): setters
return at once and the signal follows, operations whose outcome matters (`device:connect()`) are
async and raise on failure. Each service's properties and methods are in [services.md](services.md).
