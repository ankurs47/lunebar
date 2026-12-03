# Config API

The API config code is written against: JavaScript, run by GJS ([language.md](language.md)). It
lives in a thin JS layer embedded in the binary (`import bar from 'lunebar'`), on top of Vala
utility classes and services exposed through GObject introspection; users never need libsoup, GIO,
JSON parsers or GObject directly ([services.md](services.md)).

Everything in the API is reactive, with fine-grained signals: the widget tree is built once, and a
changed value updates only the properties that read it. Nothing is rebuilt or diffed, so focus,
scroll position and typed text survive updates. Built-in widgets are written against the same API,
so custom widgets can do anything a built-in can. Names are `snake_case`, matching the GObject API
underneath. The exact names below are drafts until #13 (config schema and JS API) settles them.

| Area | API (draft) | Notes |
| --- | --- | --- |
| Reactive state | `bar.state(init)`, `s.get/set/update/peek/map`, `bar.derive(fn)`, `bar.effect(fn)`, `bar.on_cleanup(fn)`, `bar.source({ init, start })` | Fine-grained signals, as in Solid. Any widget property may be a function; it re-runs only when the signals it read change. Details in [Reactivity](#reactivity) |
| Polling | `bar.poll({ every: '5s', fn: async () => ... })` | Runs on the main loop; errors are logged, never crash the bar |
| Concurrency | `await bar.all(f, g, ...)`, `await bar.race(f, g, ...)` | Run async functions together in the current owner. `all` resolves with every result (the first error cancels the rest and rejects); `race` resolves with the first and cancels the others, for timeouts and fallbacks |
| Streams | `bar.watch.file(path)`, `bar.socket(path)`, `bar.process({ cmd: [...] })` | Line, JSON or message streams as signals; sockets can also send. `process` exists but is never required |
| Network | `bar.http.request({ method, url, headers, body, json, timeout })`, `bar.http.get/post/put/patch/delete`; `bar.ws({ url, request_id, on_message, on_close })` | HTTP: responses come back parsed (`r.json`, `r.text`); timeouts and rate limits by default; conditional requests per URL (`If-None-Match`/`If-Modified-Since`, a `304` returns the cached body) and the server's `X-Poll-Interval` respected by `bar.poll`. WebSocket: reconnects with backoff, keepalive pings, JSON messages, `ws.send(msg)`, `await ws.request(msg)` matched by the `request_id` field; closes with its owner |
| D-Bus | `bar.dbus.system/session.proxy(name, path, iface)`, `await p.call(method, ...args)`, `p.on(signal, fn)`, `bar.dbus.system.watch_name(name)`, `.objects(name, path)` | Properties are reactive state; signals become events; name owners and ObjectManager trees are signals |
| Services | `svc.audio`, `svc.network`, `svc.bluetooth`, `svc.battery`, `svc.power`, `svc.media`, `svc.compositor`, `svc.system`, `svc.brightness`, `svc.tray`; `bar.service(name, setup)` for custom ones | Each property is a signal (`svc.audio.volume.get()`; writable ones take `.set(v)`), methods are forwarded. Details in [services.md](services.md) |
| Widgets | `w.row`, `w.label`, `w.icon`, `w.image`, `w.button`, `w.slider`, `w.graph`, `w.each`, `w.show` … | Each maps to one GTK widget and takes the common props (`class`, `id`, events). Full list in [widgets.md](widgets.md) |
| Dropdowns | `dropdown: dd => ...` on any widget, or `w.dropdown({ content, align, ... })`; `bar.dropdown.open/close/toggle(name)`, `bar.dropdown.current`; `bar.dropdowns.*` (built-in contents) | Content built on each open and disposed on close; one open at a time; click-only until text entries land (#70). Details in [dropdowns.md](dropdowns.md) |
| Actions | `on_click`, `on_scroll`, `on_right_click`; `bar.ipc.on(name, fn)` | IPC lets keybindings open dropdowns |
| Secrets | `await bar.secret(name)` | Reads from the keyring or a file; never logged |

Syntax: plain JS objects and functions, with no build step, so error line numbers point at the
user's file. Signals have a `.map(fn)` method so most dynamic properties need no wrapper function:
`w.label({ text: player.map(p => p.title) })`. Containers take their children as an array:
`w.row({ spacing: 4 }, [a, b])`, or `w.row([a, b])`. Editor completion and type checking come from
TypeScript definitions generated from the API's introspection data.

## Reactivity

Signals hold values; computations read them and re-run when they change. A computation is a widget
property given as a function or signal, a `bar.derive`, or a `bar.effect`. Reading a signal with
`.get()` inside a computation subscribes it; nothing else does.

| API | What it does |
| --- | --- |
| `bar.state(init, opts)` | A writable signal. `opts.equals` replaces the equality check (below) |
| `s.get()` | Current value; subscribes the running computation |
| `s.peek()` | Current value without subscribing |
| `s.set(v)` | Sets the value now; dependents update in the next flush |
| `s.update(fn)` | `s.set(fn(s.peek()))` |
| `s.map(fn)` | Shorthand for `bar.derive(() => fn(s.get()))` |
| `bar.derive(fn)` | A read-only signal computed from others, cached; notifies only when its result changes |
| `bar.effect(fn)` | Runs `fn` now and again whenever what it read changes. For side effects: a notification when the battery is low, a fetch when a selected city changes. May be `async` |
| `bar.on_cleanup(fn)` | Runs `fn` when the current owner (below) is disposed or the effect re-runs |
| `bar.source({ init, start })` | A read-only signal whose `start(set)` runs under its own owner while anything subscribes, and is disposed when nothing does |

Service properties, D-Bus properties, `bar.poll` and the stream APIs all return signals of the same
kind; only writable service properties accept `set`.

**Sync and async.** Properties, `bar.derive` and `.map` run synchronously: returning a Promise from
one is an error that points to `bar.effect` or `bar.poll`. A `bar.effect` may be `async`. Only reads
before its first `await` are tracked (as in Solid). If a dependency changes while a run is awaiting,
that run is cancelled: the `bar.*` calls it started are aborted, its cleanups run, and a fresh run
starts, so a slow response never overwrites a newer one.

**Batching and timing.** `set` changes the value at once (a following `get` sees it) and schedules
one flush on the GLib main loop at a priority just above GTK's redraw. Everything set in one
callback, or notified together by services, lands in one flush and one frame. No explicit
`bar.batch` is needed. Within a flush, derived signals update before the properties and effects
that read them, so nothing sees a mix of old and new values. An effect that keeps setting what it
reads is stopped after 100 rounds with an error.

**Equality.** A `set` whose value equals the old one does nothing. The default check is
`Object.is`: values for strings, numbers and booleans (`NaN` equals `NaN`, which suits the services'
"unknown is `NaN`" rule), identity for objects and arrays. No deep comparison: it costs time on
every set and needs cycle handling. A new object with the same contents (a poll returning the same
JSON) still notifies, but derived values and `.map` results usually come out equal and stop the
update there. `opts.equals` takes a function, or `false` to notify on every set.

**Objects are replaced, not mutated.** Changing an object or array in place and setting it again
does nothing, because it's the same object. Lists are replaced whole
(`s.update(l => [...l, item])`); `w.each` matches rows by key, so a replaced list only builds rows
whose key is new, and kept rows get their changed item through their item signal. No list-update
helpers in v1.

**Ownership and disposal.** Every computation belongs to the owner that was current when it was
created: the config root, a bar on an output, a `w.show`/`w.match` branch, a `w.each` row, a
dropdown's content, or a running effect. Disposing an owner disposes everything under it:
subscriptions are dropped, `bar.on_cleanup` handlers run, pending `bar.*` calls are aborted, and
polls, timers and service holds created there stop. Owners are disposed when a branch switches
away, a row's key disappears, a dropdown closes, or an output is unplugged. Signals and polls at
the top level of `init.js` belong to the root and live as long as the process (the bar restarts
when the config changes). Disposal follows owners, not GTK widget lifetimes: a widget can be removed
from its parent for a moment (a stack page) without losing its bindings.

**Errors.** A computation that throws is logged with `file:line` and shown in `.lunebar-error`. A
property keeps its last value, a derive its last result; other computations carry on. Writing to a
signal from inside a property or derive is an error; that's what effects are for.

**Vala services as signals.** Each GObject property of a service becomes a signal in the same graph
(one per property, e.g. `svc.audio.volume` and `svc.audio.muted`, not one per service), fed by the
property's `notify`, so a volume change doesn't wake a widget that only reads `muted`. A service's
list model is presented as a signal of an array of its items, live objects keyed by `id`; `w.each`
accepts the model directly too. Writable properties are writable signals: `svc.audio.volume.set(50)`
sends the request, and the signal moves when the daemon confirms. Methods are forwarded as they are
(`svc.media.play_pause()`, `await device.connect_device()`). Each service's properties and methods
are in [services.md](services.md).
