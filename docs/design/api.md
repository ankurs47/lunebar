# Config API

The API config code is written against: JavaScript, run by GJS ([language.md](language.md)). It
lives in a thin JS layer embedded in the binary (`import bar from 'lunebar'`), on top of Vala
utility classes and services exposed through GObject introspection; users never need libsoup, GIO,
JSON parsers or GObject directly ([services.md](services.md)). The names here were settled in #13;
the config schema they're used in is [config.md](config.md).

Everything in the API is reactive, with fine-grained signals: the widget tree is built once, and a
changed value updates only the properties that read it. Nothing is rebuilt or diffed, so focus,
scroll position and typed text survive updates. Built-in widgets are written against the same API,
so custom widgets can do anything a built-in can.

**Names are `snake_case` throughout** (`on_click`, `max_chars`, `bar.on_cleanup`), matching the
GObject API underneath: service properties and methods reach JS through introspection as
`snake_case`, and a camelCase JS layer would leave config code mixing both styles in one
expression (`svc.audio.sink.get().make_default()` beside `onClick`). D-Bus member names keep their
own spelling (`p.call('GetAll')`). The module is a single default export, `bar`; configs usually
bind `const { widgets: w, services: svc } = bar`.

| Area | API | Notes |
| --- | --- | --- |
| Reactive state | `bar.state(init, opts)`, `s.get/peek/set/update/map`, `bar.derive(fn)`, `bar.effect(fn)`, `bar.on_cleanup(fn)`, `bar.source({ init, start })`, `bar.history(signal, n)` | [Reactivity](#reactivity) |
| Time | `bar.poll({ every, fn, init, align })`, `bar.sleep(s)`, `bar.after(s, fn)`, `bar.every(s, fn)` | [Time and polling](#time-and-polling) |
| Concurrency | `await bar.all(f, g, ...)`, `await bar.race(f, g, ...)` | Run async functions together in the current owner. `all` resolves with every result (the first error cancels the rest and rejects); `race` resolves with the first and cancels the others, for timeouts and fallbacks |
| Network | `bar.http.request(opts)`, `bar.http.get/post/put/patch/delete(url, opts)`, `bar.ws(opts)` | [Network](#network) |
| Processes and files | `await bar.exec(cmd, opts)`, `bar.spawn(cmd)`, `bar.process(opts)`, `bar.socket(opts)`, `bar.watch.file(path, opts)` | [Processes, sockets and files](#processes-sockets-and-files) |
| D-Bus | `await bar.dbus.system/session.proxy(name, path, iface)`, `p.prop(name)`, `await p.call(method, ...args)`, `p.on(signal, fn)`, `bus.watch_name(name)`, `bus.objects(name, path)` | [D-Bus](#d-bus) |
| Secrets | `await bar.secret(name)` | Keyring, then a file; never logged |
| Services | `svc.audio`, `svc.network`, `svc.bluetooth`, `svc.battery`, `svc.power`, `svc.media`, `svc.compositor`, `svc.system`, `svc.brightness`, `svc.tray`; `bar.service(name, setup)` | [Services in JS](#services-in-js) and [services.md](services.md) |
| Widgets | `w.row`, `w.label`, `w.button`, `w.each`, `w.show`, ... and the built-ins (`w.clock`, `w.volume`, ...) | [Widget syntax](#widget-syntax); primitives in [widgets.md](widgets.md) |
| Dropdowns | `dropdown: dd => ...` on any widget, or `w.dropdown({ content, align, ... })`; `bar.dropdown.open/close/toggle(name, { output })`, `bar.dropdown.current`; `bar.dropdowns.*` (built-in contents) | [dropdowns.md](dropdowns.md) |
| Icons | `bar.icon.<name>` (`bar.icon.cpu`, `bar.icon.github`), `bar.icon.battery/volume/wifi/brightness(level, ...)` | Named icons embedded in the binary, with Nerd Font glyphs as an opt-in style. [icons.md](icons.md) |
| IPC | `bar.ipc.on(name, fn)` | `lunebar msg call <name> [args...]` runs `fn(...args)` and prints what it returns (#17) |
| Environment | `bar.caps`, `bar.hostname`, `bar.config_dir`, `bar.try_import(path)`, `bar.merge(...configs)`, `bar.default_config`, `bar.defaults` | `bar.caps` is a frozen object of booleans, fixed at startup ([capabilities.md](capabilities.md)); `bar.defaults` holds built-ins' default lists (`quick_settings_tiles`, [builtins.md](builtins.md)); the rest are in [config.md](config.md) |
| Apps | `bar.apps.lookup(app_id)` | The app's desktop entry, through the same lookup as app icons ([icons.md](icons.md#resolving)): `{ name, icon, actions: [{ id, name }], launch(), launch_action(id) }`, or `null`. Used by the taskbar's app menu |
| Logging | `console.log/warn/error` | GJS's console; goes to the journal (or stderr) with `file:line` |

Durations are seconds, as everywhere in Lunebar, given as a number (`every: 5`) or a string with a
unit (`'500ms'`, `'5s'`, `'2m'`, `'1h'`).

## Widget syntax

Plain JS objects and functions, with no build step, so error line numbers point at the user's file:

```js
w.row({ spacing: 4, class: 'cpu' }, [
    w.icon(bar.icon.cpu),
    cpu.map(c => `${Math.round(c)}%`),   // a signal as a child: a label
    w.graph({ values: bar.history(cpu, 30), kind: 'area' }),
])
```

- **`w.<primitive>(props, children)`.** Both arguments are optional: `w.row([a, b])`,
  `w.row({ spacing: 4 })`. Leaves with one main value take it alone: `w.label('text')`,
  `w.icon(bar.icon.cpu)`.
- **Any prop may be a value, a signal or a function** that re-runs when the signals it reads change
  (`label: () => ...`). Signals' `.map(fn)` covers most cases without a wrapper function. The
  exceptions are listed in [widgets.md](widgets.md) (`name`, `id`, `dropdown`, the `on_*`
  handlers).
- **Children** are an array of: widgets; strings, numbers and signals, which become labels; `null`,
  `false` and `undefined`, which are skipped; nested arrays, which are flattened; and functions,
  which are components (below).

**Decision: `w.*` returns a blueprint, not a GTK widget.** A blueprint is a frozen description
(primitive, props, children, and where in the user's code it was created). It is built into GTK
widgets each time it's mounted: once per bar it's placed on, on each dropdown open, once per
`w.each` row. That's what lets one config serve every output: `left` in the example in
[config.md](config.md) is placed on two bars and built twice, and hotplugging a monitor builds it
again. It also lets `lunebar check` validate widgets without a display. A blueprint can be placed
any number of times; building it never changes it.

**Shared and per-mount state.** Signals created at the top level of a module are shared by every
mount: one poll feeds every output's GitHub widget. State that each mount needs of its own goes in
a **component**, a function in a child position, called once per mount, under that mount's owner,
with the mount's context:

```js
const counter = ({ output }) => {          // called per bar: each output counts on its own
    const n = bar.state(0);
    return w.button({ label: n.map(String), on_click: () => n.update(x => x + 1) });
};

right: [counter, w.tray()],
```

The context is `{ output, bar }`: the output's `{ connector, make, model, description }` and the
bar's name. Built-in widgets use it the same way (the workspaces widget shows its own output's
workspaces). A plain function that returns a blueprint (`const github = opts => w.button(...)`) is
just a helper; it runs once, where it's called.

**Rejected:**

- **JSX.** GJS has no JSX transform, so it needs a build step, which breaks line numbers and adds a
  toolchain to a config folder. The function form is about as short.
- **Widgets built at once** (`w.row(...)` returning a `Gtk.Box`). One GTK widget can't sit on two
  bars, so every multi-output config would have to wrap its layout in functions.
- **Tagged templates** (`` html`<row>...` ``). Strings lose completion and type checking.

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
| `bar.derive(fn, opts)` | A read-only signal computed from others, cached; notifies only when its result changes |
| `bar.effect(fn)` | Runs `fn` now and again whenever what it read changes. For side effects: a notification when the battery is low, a fetch when a selected city changes. May be `async`. Returns a function that stops it |
| `bar.on_cleanup(fn)` | Runs `fn` when the current owner (below) is disposed or the effect re-runs |
| `bar.source({ init, start, linger })` | A read-only signal whose `start(set)` runs under its own owner while anything subscribes, and is disposed `linger` seconds (default 0) after nothing does |
| `await s.ready()` | Resolves with a fresh value: at once for plain signals and running feeds with a snapshot; otherwise starts the feed and waits for its first result (5 s timeout) |
| `bar.family(make, { linger })` | A function of a key that returns one shared signal per key, made under the owner `bar.family` was called in and dropped when unread. Also given to services as `family` ([Services in JS](#services-in-js)) |
| `bar.history(signal, n)` | A signal of the last `n` values of `signal`, for `w.graph` |

Service properties, D-Bus properties, `bar.poll` and the stream APIs all return signals of the same
kind; only writable ones accept `set`.

**Sync and async.** Properties, `bar.derive` and `.map` run synchronously: returning a Promise from
one is an error that points to `bar.effect` or `bar.poll`. A `bar.effect` may be `async`. Only reads
before its first `await` are tracked (as in Solid). If a dependency changes while a run is awaiting,
that run is cancelled: the `bar.*` calls it started are aborted, its cleanups run, and a fresh run
starts, so a slow response never overwrites a newer one.

How the owner survives an `await` is the part to prove in the reactive core (#24). JavaScript has no
async context, so after an `await` the code no longer knows which run it belongs to. Lunebar's own
Promises can carry it: each `bar.*` call records the owner current when it's made, rejects with an
`AbortError` (which effects and polls ignore) when that owner is disposed, and restores the owner
while the code awaiting it resumes. Awaiting a Promise Lunebar didn't make (`setTimeout`, a user's
own `new Promise`) loses the owner, so calls after it aren't cancelled with the run; `bar.sleep`
exists for that reason. If restoring the owner proves unreliable in GJS, the fallback is explicit:
an async effect receives its run (`bar.effect(async run => ...)`, with `run.cancelled`), and
`bar.*` calls take it as an option.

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
created: the config root, a bar on an output, a component, a `w.show`/`w.match` branch, a `w.each`
row, a dropdown's content, or a running effect. Disposing an owner disposes everything under it:
subscriptions are dropped, `bar.on_cleanup` handlers run, pending `bar.*` calls are aborted, and
polls, timers and service holds created there stop, and its reads of service fields count no
more toward their feeds. Owners are disposed when a branch switches
away, a row's key disappears, a dropdown closes, or an output is unplugged. Signals and polls at
the top level of a module belong to the root and live as long as the process (the bar restarts
when the config changes). Disposal follows owners, not GTK widget lifetimes: a widget can be removed
from its parent for a moment (a stack page) without losing its bindings.

**Errors.** A computation that throws is logged with `file:line` and shown in `.lunebar-error`. A
property keeps its last value, a derive its last result; other computations carry on. Writing to a
signal from inside a property or derive is an error; that's what effects are for.

## Time and polling

| API | What it does |
| --- | --- |
| `bar.poll({ every, fn, init, align })` | A read-only signal of `fn()`'s latest result, which may be async. `init` is the value before the first result (default `null`). `align: true` ticks on wall-clock multiples of `every` (a clock showing minutes updates at :00). Has `.refresh()` (run now) and `.error`, a signal of the last failure or `null` |
| `await bar.sleep(s)` | Resolves after `s`; aborted with its owner |
| `bar.after(s, fn)`, `bar.every(s, fn)` | One-shot and repeating timers that stop with their owner; each returns a function that cancels it |

**A poll runs only while something reads it**, like `bar.source`: a poll whose only reader is a
dropdown stops when the dropdown closes, wherever the poll was declared. While nobody reads it, it
keeps its last value; when a reader comes back and the value is older than `every`, it runs at once.
A failing `fn` is logged once per run of failures, keeps the last value, and sets `.error`. Runs
never overlap: a slow `fn` delays the next tick rather than starting a second run. When `fn` makes
HTTP requests, a server's `X-Poll-Interval` stretches `every` (GitHub's notifications API sends
one).

## Network

**HTTP.** `bar.http.request({ method, url, query, headers, body, json, timeout, check })`, and
`bar.http.get(url, opts)` and the other verbs as shorthands. `json` sends a JSON body with its
content type; `query` is an object of query parameters; `timeout` defaults to 10 s.

- The response is `{ status, ok, headers, text, json }`. `json` parses on first access and throws
  a clear error if the body isn't JSON.
- **A non-2xx status rejects** with an `HttpError` carrying `status` and `response`, so a poll keeps
  its last value on a 500 or a 401 instead of showing an error page's JSON. `check: false` resolves
  with any status, as `fetch` does.
- Conditional requests per URL are automatic (`If-None-Match`/`If-Modified-Since`; a `304` returns
  the cached body), and rate-limit responses (`429`, `Retry-After`) back off.

**WebSocket.** `bar.ws({ url, headers, protocols, request_id, on_open, on_message, on_close })`
returns a connection that reconnects with backoff, sends keepalive pings and closes with its owner.

| Member | What it does |
| --- | --- |
| `ws.send(msg)` | Sends an object as JSON, or a string as it is |
| `await ws.request(msg)` | Sets `msg[request_id]` to a fresh number and resolves with the reply carrying the same id |
| `ws.subscribe(msg, fn)` | Like `request`, then sends every later message with that id to `fn` instead of `on_message`. Returns `{ ready, close() }`: `ready` resolves with the reply. For protocols like Home Assistant's and JSON-RPC's |
| `ws.connected` | A signal |
| `ws.close()` | Closes for good |

Messages that parse as JSON arrive as objects, others as strings. `on_message(msg, ws)` and the
other callbacks may be `async`.

## Processes, sockets and files

| API | What it does |
| --- | --- |
| `await bar.exec(cmd, { stdin, env, cwd, timeout, check })` | Runs a command to completion and resolves with `{ stdout, stderr, status }`. `cmd` is an array (no shell; `['sh', '-c', '...']` when one is wanted). A non-zero status rejects unless `check: false`; `timeout` defaults to 10 s |
| `bar.spawn(cmd)` | Starts a program detached from the bar (an app launched from a click); never waited on, not stopped with its owner |
| `bar.process({ cmd, env, on_line, on_exit, restart })` | A long-running child whose stdout arrives line by line. Returns `{ running, write(text), kill() }`, `running` a signal; killed with its owner. `restart: true` restarts it with backoff when it exits (`swaync-client --subscribe-waybar`) |
| `bar.socket({ path, framing, on_open, on_message, on_close })` | A Unix socket client; `framing` is `'lines'` (default) or `'json'` (one JSON value per line). Returns `{ send, connected, close() }`; reconnects with backoff (a compositor's event socket) |
| `bar.watch.file(path, { format })` | A signal of a file's contents, re-read when it changes: `format` is `'text'` (default), `'lines'` or `'json'`; `null` while the file doesn't exist |

Streams are callbacks rather than signals of the last message: a signal would drop all but the last
of several messages arriving in one flush, which is wrong for events. State built from them goes
into a `bar.state`.

## D-Bus

`await bar.dbus.system.proxy(name, path, iface)` (or `bar.dbus.session`) introspects the object
once, so calls convert JS values to the right D-Bus types without signatures in config code.

| API | What it does |
| --- | --- |
| `p.prop(name)` | The property as a signal, kept current from `PropertiesChanged`; writable properties take `.set(v)` |
| `await p.call(method, ...args)` | Calls a method; resolves with its result (a single value, or an array for several) |
| `p.on(signal, fn)` | `fn(...args)` for each emission, until the owner is disposed |
| `bus.watch_name(name)` | A signal: `true` while the name has an owner |
| `bus.objects(name, path)` | A signal of an ObjectManager tree: `{ [path]: { [iface]: { prop: value } } }` |

## Secrets

`await bar.secret(name)` looks the secret up in the keyring (libsecret, attributes
`{ application: 'lunebar', name }`), then in `~/.config/lunebar/secrets/<name>`, which must not be
readable by others. It rejects naming both places when neither has it. Secrets are never logged,
and `lunebar secret set <name>` stores one in the keyring (#17).

## Services in JS

**Vala services** reach config code as `svc.<name>` (`bar.services.<name>`), each wrapped once, on
first access, so it looks like a custom service:

- **Each GObject property is a signal** of the same name, fed by its `notify`: `svc.audio.volume`,
  `svc.audio.muted`. Writable properties are writable signals (`svc.audio.volume.set(50)` sends the
  request; the signal moves when the daemon confirms).
- **A list model is a signal of an array** of live items, rebuilt on `items-changed`. Items are
  wrapped the same way (their properties are signals), and each GObject keeps one wrapper, so an
  item's identity is stable across updates and `w.each` keeps its row.
- **Construct-only properties are plain values** (`item.id`), since they never change.
- **Structs are frozen plain objects** inside their signal (`svc.system.memory.get().percent`).
- **Methods are forwarded**; `async` ones return Promises. GObject's own `connect`, `disconnect`,
  `notify` and friends are hidden; `.gobject` is the raw object for anything the wrapper doesn't
  cover.
- **GObject signals are events**: `svc.media.on('seeked', ({ player, position }) => ...)`. The
  handler belongs to the current owner and keeps the event's feed running while registered; `on`
  returns a function that removes it ([services.md](services.md#lifecycle)). Unknown event names
  throw with a suggestion.

`w.each` gives `row` what keeps it current: a live item as it is (its fields are already signals:
`row: sink => w.label({ text: sink.name })`), and a plain value as a signal of that value
(`row: n => w.label({ text: n.map(x => x.title) })`). `key` defaults to `'id'`.

**Custom services** are made with `bar.service(name, setup)`:

Custom services follow the built-in services' lifecycle ([services.md](services.md#lifecycle), #102):
work runs while what it produces is read, and stops a linger period after the last reader goes.
Readers never name the work; they read signals.

```js
export default bar.service('weather', ({ available, feed, family }) => {
    // A poll is already a feed: it runs only while a widget reads `current`.
    const current = bar.poll({ every: '10m', fn: async () =>
        (await bar.http.get('https://weather.example/now', { query: { city: 'Pune' } })).json });

    // Live alerts are a stream: the socket is open while anything reads `alerts` or listens for
    // `issued` (svc.weather.on('issued', a => ...)).
    const live = feed('alerts', ({ ready }) => {
        bar.ws({ url: 'wss://weather.example/alerts', on_message: msg => {
            for (const a of msg.new) issued.emit(a);   // happened: an event
            alerts.set(msg.active);                    // is: state
            ready();
        } });
    });
    const alerts = live.state([]);
    const issued = live.event('issued');

    // A signal per city, made when first asked for, shared by every reader, dropped when unread.
    const forecast = family(city => bar.poll({ every: '1h', fn: async () =>
        (await bar.http.get('https://weather.example/forecast', { query: { city } })).json }));

    return { current, alerts, forecast, refresh: () => current.refresh() };
});
```

- `setup` runs once, on first access to any member of the service, under the service's own owner,
  which lives for the process. It only declares: polls, sources and feeds start when read. `name`
  is `snake_case`, unique, and used in logs and errors (`weather: refresh: ...`).
- `available` is a writable signal, starting `true`; a feed that has to connect first sets it to
  `false` when it starts.
- **`feed(name, start, { linger })`** declares work that produces several signals (a socket, a
  subscription). `f.state(init)` makes a writable signal belonging to the feed: while any of them
  (or anything derived from them) has a subscriber, `start({ ready })` runs under the feed's own
  owner, which is disposed `linger` seconds (default 10) after the last subscriber goes. Stopped,
  the signals keep their last values. `start` calls `ready()` once its first snapshot is in, which
  resolves the signals' `ready()`. `await f.use()` starts the feed for one linger period when
  nothing reads it and resolves when it's ready, for methods that need the connection (`toggle`
  above). A signal that needs no shared work is a `bar.poll` or `bar.source`, which are feeds of
  one signal already.
- **`f.event(name)`** declares an event on the feed and returns an emitter, `emit(payload)`, for
  the feed's code to call. The service object gets `on(name, fn)`: a handler belongs to the current
  owner and counts as a subscriber, so it keeps the feed running. Events are for what happened, not
  what is (a Home Assistant `doorbell_pressed`, a webhook); anything with a current value is a
  signal.
- **`family(make, { linger })`** returns a function of a key (one or more JSON-serializable
  arguments). The first call with a key runs `make(...key)` under the service's owner, not the
  caller's, so the signal outlives the dropdown that asked for it; later calls with an equal key
  return the same signal. The signal is dropped (its poll stopped and forgotten) a linger period
  after its last subscriber goes. This is the shape for parameterised data: a Prometheus query, a
  Home Assistant entity, a stock symbol.
- **`when_held(key, fn)`** remains for intents, work a user asks for that no signal read implies
  (start a discovery, refresh faster): `fn` runs under its own owner while at least one hold on
  `key` exists. Data is never held; it's read.
- The returned object's members (signals, functions, async functions, families) are the service,
  plus `available` (read-only) and `hold(key)` for declared intents, which returns
  `{ release() }`; a hold taken inside an owner (a dropdown) is released with it. Holding an
  undeclared key is an error.

A generic Prometheus client shows the split between a service and what's read from it: the service
knows the server; widgets name the queries, and identical queries share one poll.

```js
export default bar.service('prometheus', ({ available, family }) => {
    const get = async (path, query) => {
        try {
            const r = await bar.http.get(`http://prometheus:9090/api/v1/${path}`, { query });
            available.set(true);
            return r.json.data.result;
        } catch (e) { available.set(false); throw e; }   // the poll keeps its last value
    };
    return {
        value: family((query, every = '30s') => bar.poll({ every, init: NaN, fn: async () =>
            Number((await get('query', { query }))[0]?.value[1] ?? NaN) })),
        range: family((query, minutes = 30, step = 60) => bar.poll({ every: step, init: [],
            fn: async () => {
                const end = Date.now() / 1000;
                const r = await get('query_range', { query, start: end - minutes * 60, end, step });
                return r[0]?.values.map(([, v]) => Number(v)) ?? [];
            } })),
    };
});

// init.js: the bar's w.system reads svc.system; its dropdown also reads these, only while open.
import prom from './services/prometheus.js';
w.system({ history: { temperature: prom.range('node_hwmon_temp_celsius{sensor="temp1"}'),
                      load: prom.range('node_load1') } })
```

Built-in widgets read services only through these shapes, so `w.battery({ source: my_battery })`
works with any object that has the signals the widget reads.
