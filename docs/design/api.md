# Config API

The JS API config code is written against: a thin layer embedded in the binary
(`import { w, svc } from 'lunebar'`) over Rust host functions. It is config code's only way to the
system. This page writes `bar.x` for the export `x`.

## Decisions

- **Least boilerplate wins.** Write the example first; if it needs a comment to explain
  boilerplate, the API is wrong.
- **One call shape: `name(content, options)`.** Content is what has no sensible default, in order;
  every other parameter goes in an options object last. No content inside options, no builders,
  setup objects or registration.
- **Options are checked** at every call that takes them, as `w.*` and the config are, including
  `bar.format.*`, `bar.dropdowns.*` and service methods (`network.join`): an unknown key or a
  value of the wrong type throws at the caller's line (`bar.socket: 'on_mesage' is not an option
  (did you mean 'on_message'?)`). An option left `undefined` counts as not given (#195, #212).
- **Bad arguments throw at the call; failures of the work reject.** Functions, signals, commands,
  durations and URLs are checked when the call is made, and the message starts with the call's
  name (`bar.exec: expected a command like ['foot'], got the string "ls"`), so it points at the
  user's line instead of surfacing later inside Lunebar (#195).
- **Errors are classes, exported:** `bar.HttpError`, `bar.ExecError`, `bar.PickError` and
  `bar.AbortError` (a call cancelled with its owner), matched with `instanceof` (#195); a failed
  host call rejects with a real instance of its class. Each, and every host failure, carries
  `e.reason`: a short text to show beside the logged `message` (`'Secrets were required'` for
  `network: join: secrets were required`; stderr's last line for an `ExecError`) (#210).
- **Signals are typed by their value:** `Signal<T>`, `State<T>`, `Derive<T>` and `Source<T>` in
  JSDoc, so `bar.state(1)` is a `State<number>` and `.map(fn)` passes `fn` a number. A state that
  starts `null` and later holds something else names its type (`/** @type {State<X | null>} */`).
  #95's generated types build on these, and type `bar.fields(s)` from `s`'s value type (#195).
- **Streams share names:** `bar.socket`, `bar.process` and `bar.ws` deliver with `on_message`, and
  every handle they return (and `ws.subscribe`'s) stops with `close()` (#195).
- **Plain values in and out:** strings, numbers, plain objects, arrays, Promises, signals. Never
  handles or wire types.
- **Cleanup is automatic** through owners; nothing a user starts needs a matching stop.
- **`snake_case` everywhere**, matching the Rust underneath; D-Bus names keep their own spelling.
- **Named exports, no default export.** `import * as bar from 'lunebar'` gives the whole API.
- **`w.*` returns blueprints**, built per mount. JSX and tagged templates were rejected.
- **Fine-grained signals** (alien-signals underneath): nothing is rebuilt or diffed.
- **"No value" has one representation per meaning:** not known yet is *pending*, a state of the
  signal; doesn't apply, or unset (a secret, a missing file), is `null`. `NaN` is never a value
  (#209).
- **Code that waits more than once is a generator** (#90).
- Durations are seconds: a number or a string with a unit (`'500ms'`, `'5s'`, `'2m'`, `'1h'`).
- **A command is a plain array** wherever work is expected: `on_*` handlers spawn it, `bar.poll`
  and `bar.follow` run it, an action's `run` spawns it (#175). A handler's command may hold
  signals and functions, read when it runs: `on_click: ['xdg-open', q.url]` (#213).
- **Anything reactive takes a value, a signal or a function** (made into a derive): props,
  children, and helpers' arguments (`bar.levels(() => …)`, `bar.history`, `bar.fields`) (#213).
- **Common shapes get a call:** behaviour widgets ([widgets.md](widgets.md#behaviour-widgets)),
  `s.choose`/`s.toggle`, `bar.fields`, `bar.levels`, `bar.format`, named parsers (#175).

## Overview

| Area | API |
| --- | --- |
| Reactive state | `bar.state`, `.get/peek/set/update/map/ready`, `bar.derive` (plain or async), `bar.action`, `bar.effect`, `bar.on_cleanup`, `bar.source`, `bar.family`, `bar.history`, `bar.persist` |
| Styles | `bar.css(text \| () => text)` |
| Time | `bar.poll`, `bar.sleep`, `bar.after`, `bar.every` |
| Concurrency | `bar.all(...)` (first error cancels the rest), `bar.race(...)` (first wins, others cancelled), `bar.all_settled(...)` (`{ value }` or `{ error }` per part once all finish; an abort still aborts the whole call) |
| Network | `bar.http.request/get/post/put/patch/delete`, `bar.http.json/text`, `bar.ws` |
| Processes and files | `bar.exec`, `bar.exec.json`, `bar.spawn`, `bar.process`, `bar.socket`, `bar.watch.file`, `bar.read` |
| D-Bus | `bar.dbus.system/session.proxy`, `p.prop`, `p.call`, `p.on`, `bus.watch_name`, `bus.objects` |
| Secrets | `bar.secret(name)` |
| Services | `svc.<name>`, `bar.service(name, setup)` |
| Widgets | `w.*`, `w.define`, `bar.check` ([widgets.md](widgets.md), [builtins.md](builtins.md)) |
| Dropdowns | `dropdown:` prop, `w.dropdown`, `bar.dropdown.open/close/toggle/current`, `bar.dropdowns.*` ([dropdowns.md](dropdowns.md)) |
| Icons | `bar.icon.<name>`, level helpers ([icons.md](icons.md)) |
| IPC | `bar.ipc.on(name, fn)` ([ipc.md](ipc.md#custom-commands)) |
| Environment | `bar.caps`, `bar.hostname`, `bar.config_dir`, `bar.try_import`, `bar.merge`, `bar.default_config`, `bar.defaults` |
| Apps | `bar.apps.lookup(app_id)`: Promise of `{ id, name, icon, actions, launch(), launch_action(id) }` or `null` |
| Logging, errors | `console.*`, `bar.errors`, `bar.errors.clear()` ([diagnostics.md](diagnostics.md)) |

**Planned, not exported yet.** This document also designs calls that don't exist yet; importing
one fails. Until they land:

| API | Issue |
| --- | --- |
| `bar.persist`, `bar.default_config` | #28 |
| `bar.errors` | #91 |
| `w.bluetooth` | #93 |
| `bar.merge` | #201 |
| `bar.defaults` | #202 |
| `bar.css` | #203 |
| `bar.all`, `bar.race`, `bar.all_settled` | #204 |
| `bar.service` | #205 |

## Widget syntax

```js
w.row([
    w.icon(bar.icon.cpu),
    cpu.map(c => `${Math.round(c)}%`),          // a signal child becomes a label
    w.graph(bar.history(cpu, 30), { kind: 'area' }),
], { spacing: 4, class: 'cpu' })
```

- Every primitive is `w.x(content, options)`, one form, no alternatives.
- Any prop may be a value, a signal, or a function re-run when what it reads changes (except
  `name`, `id`, `dropdown`, `on_*`).
- Children: widgets; strings, numbers and signals (labels); `bar.icon` references (icons);
  `null`/`false`/`undefined` (skipped); nested arrays (flattened); functions (components). A
  signal child hides while its value is pending, `null`, `false` or `''`, so an error line is one
  expression (`join.error.map(e => e && e.reason)`); `0` shows. A function child stays a
  component, called once per mount, whatever it returns: text built from several signals is a
  `derive` child.
- Handlers (`on_click`, `on_scroll`, `on_hover`, …) get the widget last:
  `on_click: (self) => self.dropdown.open()`. `self.dropdown` has `open()` and `close()`, and is
  `null` without a dropdown.

**Blueprints.** `w.*` returns a frozen description that is built into GTK widgets on each mount:
per bar, per dropdown open, per `w.each` row. One config thus serves every output and hotplug, and
`lunebar check` validates without a display.

**Components.** Top-level signals are shared by every mount. Per-mount state goes in a function
in a child position, called once per mount under its owner with `{ output, bar }`:

```js
const counter = ({ output }) => {
    const n = bar.state(0);
    return w.button(n, { on_click: () => n.update(x => x + 1) });
};
```

## Reactivity

| API | What it does |
| --- | --- |
| `bar.state(init)` | Writable signal; without `init`, pending until set |
| `s.get()` / `s.peek()` | Value, subscribing / not subscribing the running computation |
| `s.pending` | Signal of whether `s` is [pending](#pending); never pending itself |
| `s.set(v)`, `s.update(fn)` | Set now; dependents update in the next flush |
| `s.map(fn)` | `bar.derive(() => fn(s.get()))` |
| `bar.derive(fn)` | Read-only, cached while subscribed, lazy: an unread derive keeps nothing running |
| `bar.derive(function* () {…}, { init, linger })` | An [async derive](#async-derives): what the generator returns. `.error`, `.updated`, `.refresh()` |
| `bar.action(fn)` | A function running `fn` as one [action](#actions) at a time: `.running`, `.error` |
| `bar.arming({ timeout })` | [Confirm by a second press](#arming): `.armed`, `.press(key, fn)`, `.disarm()`, `.line(key)` |
| `bar.effect(fn)` | Runs now and on change; may wait; returns a stop function |
| `bar.on_cleanup(fn)` | Runs when the current owner is disposed or the effect re-runs |
| `bar.source(start, { init, linger })` | `start(set)` runs under its own owner while subscribed, stopped `linger` s (default 0) after |
| `await s.ready()` | A fresh value: at once if running, else starts the feed; a pending signal's first value (5 s timeout) |
| `bar.family(make, { linger })` | One shared signal per key, dropped when unread |
| `bar.history(value, n)` | Signal of the last `n` values |
| `s.choose(a, b)` | `a` while a boolean signal is true, else `b` |
| `s.toggle()` | Sets a writable boolean signal to its opposite |
| `bar.fields(s)` | A signal of an object as an object of field signals, like a `w.each` row. One level deep: a nested object is `fields()` again. A field holding a writable signal is writable: `set` goes to the current item's, and does nothing while the item is pending or `null` (`w.switch(fields(svc.media.player).shuffle)`) |
| `bar.levels(value, { warning: 70, critical: 90 }, { below })` | Exclusive threshold classes for `class:`; the most severe level reached wins. `below: true` for low-is-bad values (`{ warning: 20, critical: 10 }`) |
| `bar.tone(value, { warning: 70, danger: 90 }, { below })` | The most severe tone reached, for the `tone` prop; `null` between levels. It replaces `bar.levels` for colour (widgets.md, "Common props") |
| `bar.format.percent/bytes/duration/celsius(v)` | The text built-ins show; `format: 'bytes'` names one. `null` is `''`; anything but a number throws |
| `bar.format.rate(bytes_per_s)` | A network rate in decimal units: `'340 KB/s'`, `'1.2 MB/s'`; `null` is `''` |
| `bar.format.duration(s, { style: 'clock' })` | `'3:45'`, `'1:02:03'`; the default style is `'2 h 10 min'` |
| `bar.format.ago(ms, now)` | `'just now'`, `'5 min ago'`, `'3 h ago'`, `'2 d ago'`; `now` defaults to `Date.now()` |
| `bar.format.time(when, strftime, { timezone })` | GLib's strftime, localized (QuickJS has no `Intl`). `when` is ms since the epoch, or `'YYYY-MM-DD'`, that day's local midnight; `timezone` an IANA name for an instant, local time by default |

Rules:

- **Effects, polls and async derives wait.** Props, `.map` and plain derives are synchronous:
  they refuse an `async` function, and a plain derive that returns a Promise is reported at the
  line that made it and keeps its last value. Only reads before the first `yield`/`await` are
  tracked. A dependency change cancels a waiting run (its calls aborted, cleanups run) and starts
  a fresh one.
- **Sets come from outside the graph:** handlers, sources, polls, feeds, timers, effects after a
  `yield`. A set inside a derive, prop or the tracked part of an effect is an error, so data flows
  one way and a flush can't loop.
- **Batching:** a set schedules one flush just above GTK's redraw priority; derives update before
  the props and effects reading them. No `bar.batch`.
- **Equality is `Object.is`**, no option and no deep compare. Replace objects, don't mutate them;
  `w.each` keys rows, so a replaced list builds only new keys.
- **Errors:** a throwing computation is logged with `file:line` (and shown in `w.errors` for a
  programming error); a prop keeps its last value.

### Pending

A signal is **pending** while it has no value yet: a `bar.state()`, `bar.poll`, `bar.source` or
`bar.follow` made without `init`, until its first set; a service field until the service's first
snapshot; a derive whose latest computation read a pending signal, including `.map` and
`bar.fields`. A cell (all but derives) stops being pending at its first set and never returns to
it: a refresh, a failure or a stopped feed keeps the last value. A derive is pending again
whenever its latest computation reads a pending signal, and then holds no value. A derive whose
first computation throws has no value either, so it is pending too.

| Read | While pending |
| --- | --- |
| `s.get()` inside a computation (a derive, a prop or child binding, an effect before its first `yield`) | Waits: the computation ends quietly and re-runs when `s` gets a value |
| `s.get()` anywhere else (handlers, timers, an effect after a `yield`) | `undefined` |
| `s.peek()` | `undefined` |
| `s.pending.get()` | `true` |

What waits, and what it shows meanwhile:

- **A derive** ends pending, quietly: no log, the rest of its function not run, so `.map(fn)`
  never calls `fn` without a value.
- **A prop binding** applies the prop's empty value: `''` for text, no icon or tooltip, no
  class from `class: { name: signal }`; a prop with no empty value (a number, a boolean) keeps what
  it shows (planned: it takes its default instead, #195). **A signal child** hides, as it does for `null`, `false` and `''`.
- **`w.show` and `w.match`** show neither branch nor fallback: the fallback means false, not
  unknown. **`w.each`** has no rows.
- **An effect** ends that run quietly; it re-runs when the value arrives.

The wait works by a read throwing an internal value that these catch; a `try { … } catch {}`
around a read swallows it, so don't catch everything around reads. `init` gives a value to show
meanwhile instead: a signal with `init` is never pending. For "Loading…":
`w.show(report.pending, 'Loading…')`. A poll whose first run fails stays pending and sets
`.error`. A poll's first run is at once when it starts; `align` shifts only later runs. A poll or
async derive whose run reads a pending signal before its first `yield` ends that run quietly
(no `.error`) and runs again when the value arrives.

### Async derives

`bar.derive(function* () {…}, { init, linger })` is a signal of what the generator returns, for
work that waits and depends on other signals (a forecast for `city.get()`):

- **Lazy:** it runs only while something reads it, and `linger` (default 0) after the last reader
  goes; unread, it starts nothing. Without `init` it's pending until the first run ends.
- **Runs** start when it gains its first reader, when something it read before its first `yield`
  changes (reads after aren't tracked), and on `refresh()`, which is bound (`on_click:
  d.refresh`). A new run cancels the one going on: its calls are aborted, its `finally` blocks
  run, and nothing it would have set lands.
- **Its value** is what the generator returns, compared with `Object.is`. A throw or a rejected
  `yield` keeps the value and sets `.error` (logged once per streak of failures); the next success
  clears `.error` and sets `.updated` (ms since the epoch, pending until a success). A cancelled
  run's `AbortError` is neither.

A poll is the same, also re-run every interval: `bar.poll` tracks its reads too, so
`bar.poll('1h', () => bar.http.get(url_for(city.get())))` refetches when `city` changes.

### Actions

`bar.action(fn)` wraps work the user starts (joining a network, a toggle that calls a daemon):

```js
const join = bar.action(function* () { yield net.join(); });
w.item({ title: net.ssid, busy: join.running, error: join.error, on_click: join })
```

- A call runs `fn` with its arguments (a handler's, `self` last) as a task of the owner the action
  was made in, not the caller's: a run started from a row's click outlives the click.
- `.running` is `true` for the run; `.error` is set to `null` as it starts and to the failure if
  it fails (logged at debug level: showing it is the caller's job).
- The returned Promise resolves with the result, or `undefined` on failure or abort; it never
  rejects, so a handler needn't catch. A call while running is ignored and resolves `undefined`.
- Disposing the owner aborts a running run (no `.error`). An action made inside a dropdown dies
  with it; one that must outlive the dropdown is made at the top level or in the bar's component.
- `.cancel()` aborts the run going on the same way (its calls rejected, its programs killed), and
  does nothing when none is: a click that cancels a screenshot whose pick nobody makes.
- Prefer a service's own busy state for a spinner, and the action for its error.

### Arming

`bar.arming({ timeout })` makes an action that mustn't run on one stray click (restart, shut down)
run on a second press within `timeout` (3 s):

```js
dropdown: () => {
    const confirm = bar.arming();
    return w.column(['reboot', 'power_off'].map(key => w.column([
        w.item({ title: key, subtitle: () => confirm.armed.get() === key ? 'Click again' : '',
                 on_click: () => confirm.press(key, () => svc.power[key]()) }),
        confirm.line(key),
    ], { class: { armed: () => confirm.armed.get() === key } })));
},
```

- `press(key, fn)` arms `key`, or runs `fn` (returning its result) and disarms if `key` is armed.
  One key is armed at a time: pressing another moves it, so a list arms one row; a lone button
  uses any key.
- `.armed` is the armed key or `null`; the timeout or `.disarm()` sets it back.
- `.line(key)` is a `w.progress` classed `.arming_line` that drains over the timeout while `key`
  is armed, hidden otherwise.
- Its timers belong to the owner it was made in. Made in a dropdown's function, it's freed with
  the dropdown, so closing it (Escape too) disarms, and every open starts disarmed.

### Patterns

**Shape once, bind fields.** A provider's quirks (`[0]`, numbers as strings, nested descriptions,
parallel daily arrays) go in one `map` that returns what's displayed; widgets only bind fields:

```js
const weather = bar.poll('10m', () => bar.http.json(url));
const now = bar.fields(weather.map(r => ({ temp: Math.round(Number(r.current.temp)), sky: r.current.weather[0].main })));
w.row([now.sky, now.temp.map(t => `${t}°`)], { status: weather })
```

**Keep the poll, `fields()` its value.** `bar.fields(bar.poll(...))` loses the poll's `.error`,
`.pending`, `.updated` and `.refresh`, so name the poll for `status:` and a Refresh button, and
take the fields separately, as above.

**`.get()` everywhere; `.peek()` only to read without subscribing** inside a computation (a
derive, a prop, an effect's tracked part). Outside one (handlers, timers) `.get()` subscribes
nothing anyway; on a service, both touch the feed ([services.md](services.md#lifecycle)).

**Store when, not how long.** Shape a countdown into an instant (`resumes_at`, ms since the epoch)
and show it against a 1 s poll made in the component that shows it, so it ticks only while shown
and needs no timer state (`blocking` is the `fields()` of a DNS blocker's shaped status):

```js
const left = () => {
    const now = bar.poll(1, () => Date.now());
    return bar.derive(() => bar.format.duration((blocking.resumes_at.get() - now.get()) / 1000, { style: 'clock' }));
};
```

**`visible` hides; `w.show` stops.** A widget hidden with `visible: false` is still built, so its
props stay subscribed and its polls keep running (and failing). `w.show(at_home, button)` disposes
the branch, stopping them; a hold made in a branch is released with it
(`w.show(scanning, () => { svc.bluetooth.hold('discovery'); return list; })`).

### Ownership

Every computation belongs to the owner current when it was created: the config root, a bar on an
output, a component, a `w.show`/`w.match` branch, a `w.each` row, a dropdown's content, a running
effect. Disposing an owner drops subscriptions, runs cleanups, aborts pending calls, stops polls,
timers and holds, and releases feed reads. Disposal follows owners, not GTK widget lifetimes.

### Generators

Every callback that may wait (effects, polls, service setup and members, event, IPC and `ws`
handlers, `bar.all`/`bar.race`) may be a generator that `yield`s where `async` would `await`:

```js
bar.effect(function* () {
    const r = yield bar.http.json(forecast_url(city.get()));  // tracked: read before a yield
    alerts.set(yield bar.http.json(r.alerts));                // still owned by this run
});
```

Lunebar resumes the generator with the owner set, so every call belongs to the run however many
waits come first; a cancelled run is ended with `return()` (its `finally` blocks run). Helpers that
wait are generators called with `yield*`; generator service members return Promises to callers.

`async` functions are accepted for one wait: after the first `await` the code no longer knows its
owner, so later calls aren't aborted with the run. JavaScript has no async context, and
QuickJS-ng's promise hooks don't fire around `await` continuations, so owners can't be restored.
Once the config has loaded, config code that makes something while no owner is set (the root,
outside any callback Lunebar runs) is warned at its line, once: `made outside any owner (after an
await?), so nothing will stop it: use function* and yield where it waits` (#195).

### Saved state

Planned (#28). `bar.persist(key, init)` is a writable signal saved in `$XDG_STATE_HOME/lunebar/state.json`. Rust
holds the values: read once at startup, handed to each new runtime, written 500 ms after the last
set and on exit, replaced atomically. Values are JSON (anything else throws at `set`). The saved
value wins over `init`; keys are global. `lunebar msg persist [clear [key]]` lists or resets them.

### Generated CSS

Planned (#203). `bar.css(() => `:root { --bar-opacity: ${1 - transparency.get()}; }`)` loads CSS built by config
code, for continuously varying values (not whole stylesheets or animation). Each call is its own
provider at `USER + 5`, display-wide, re-parsed at most once per flush, removed with its owner. A
result that doesn't parse keeps the previous CSS and is reported. Don't call it in a per-bar
component.

## Time and polling

| API | What it does |
| --- | --- |
| `bar.poll(every, fn, { init, align, linger })` | Signal of `fn()`'s latest result, an [async derive](#async-derives) also re-run every interval. `align: true` ticks on wall-clock multiples. `.refresh()` (bound), `.error`, `.updated` |
| `bar.poll(every, cmd, { init, align, linger, parse, pick })` | The same over a command's stdout |
| `await bar.sleep(s)` | Aborted with its owner |
| `bar.after(s, fn)`, `bar.every(s, fn)` | Timers that stop with their owner; return a cancel function |

A poll runs only while read (and `linger`, default 0, after); unread it keeps its last value and
runs at once when read again if stale. Failures are logged once per streak and set `.error`. Runs
never overlap: the next tick waits for a run to end, and a tracked change or `refresh()` cancels
the run going on before starting another. Unaligned polls of
a second or more share `timeout_add_seconds` wakeups. HTTP `X-Poll-Interval` stretches `every`.

**Suspend:** GLib's timers and the monotonic clock stop while the machine sleeps, so a poll counts
time slept (what the wall clock gained on the monotonic one) as waited. On logind's
`PrepareForSleep(false)`, every running poll that's waiting reschedules from the clocks: stale
ones run at once, aligned ones land on the next multiple (#126). `bar.after`, `bar.every` and
`sleep` don't: they're relative delays, and resume where they were.
A widget hidden with `visible` still reads its polls; `w.show` stops them ([Patterns](#patterns)).

## Network

**HTTP:** `bar.http.request(url, { method, query, headers, body, json, timeout, check, pick })`
and verb shorthands (`get`, `post`, `put`, `patch`, `delete`). Response `{ status, reason, ok,
headers, text, json, picked }`: header names in lower case, `json` parses `text` lazily, `picked`
is `pick`'s result on a 2xx body (which then leaves `text` empty). `query` values are encoded;
arrays repeat the key, `null` is left out. `json` is sent with `Content-Type: application/json`.
A non-2xx status rejects with `bar.HttpError` (`e.status`, `e.response`, `e.reason` like
`'404 Not Found'`; the message leaves out the query) unless `check: false`. Timeout 10 s; ends with its owner.

`await bar.http.json(url, opts)` is the body parsed as JSON (or `pick`'s result), `await
bar.http.text(url, opts)` the body as text: `request`'s options, without `check` (a non-2xx status
always rejects) and, for `text`, `pick`. A fetch is one line:
`bar.poll('10m', () => bar.http.json(url))`.

One libsoup session serves the process; its cache (`$XDG_CACHE_HOME/lunebar/http`, 4 MB) makes
conditional requests automatic. A `429` or `503` with `Retry-After` (a `429` without one: 60 s,
at most an hour) holds back requests to that host, which reject at once until it passes. In a
poll's run, `X-Poll-Interval` stretches that poll's interval.

**WebSocket:** `bar.ws(url, { headers, protocols, request_id, unsubscribe, on_open, on_message,
on_close })` reconnects with backoff (as `bar.socket`), pings every 30 s (a pong late by 10 s drops
the connection), and closes with its owner. Members: `send(msg)` (objects as JSON),
`await request(msg, { timeout })`, `subscribe(msg, fn)` → `{ ready, close() }`,
`await wait(match, { timeout })`, `connected` (signal), `close()`. Messages arrive parsed when
they're JSON, else as text; binary frames are dropped.

`wait` resolves with the first message `match(msg)` accepts, which then goes nowhere else: for a
handshake in `on_open` (`s.send(auth); yield s.wait(m => m.type === 'auth_ok')`). It rejects after
`timeout` (10 s) or when the connection closes, and ends with its owner. `unsubscribe: id => msg`
gives the message sent when a subscription with that id closes while connected.

`request` and `subscribe` set `msg[request_id]` (`'id'` by default) to a number of their own, and
a message carrying it is theirs rather than `on_message`'s. `request` resolves with the first such
message; it rejects while disconnected, after `timeout` (10 s) or when the connection closes,
and ends with its owner. `subscribe` passes `fn` every such message and `ready` resolves with the
first (an `AbortError` if closed before it); it ends with the caller's owner. Subscriptions go out once `on_open` has finished (it may authenticate
first) and again, with new ids, after each reconnect.

## Processes, sockets and files

| API | What it does |
| --- | --- |
| `await bar.exec(cmd, { env, timeout, check, pick })` | Runs to completion: `{ stdout, status, stderr }`, stdout without its final newline, stderr its last 4 KB in whole lines (all of it is logged too); `pick`'s result is `picked`. `cmd` is an array (no shell). A missing program is status 127 (stderr `'<program>: not found'`). Non-zero rejects with `bar.ExecError` (`e.result`, `e.reason`) unless `check: false`; timeout 10 s; killed with its owner. It waits for stdout and stderr to close, so a program that leaves a child behind holding them (wl-copy) is `bar.spawn`'s. Its stdin is empty (`/dev/null`), so one that reads stdin when it isn't a terminal (slurp) doesn't wait on it; giving it `stdin` and `cwd` waits for #94 |
| `await bar.exec.json(cmd, { env, timeout, pick })` | stdout parsed as JSON, or `pick`'s result; non-zero always rejects with `bar.ExecError` |
| `bar.spawn(cmd)` | Detached; never waited on or stopped |
| `bar.process(cmd, { env, framing, on_message, on_exit, restart })` | Long-running child, stdout by line; `{ running, write, close }`; `close()` or its owner kills it; `restart: true` restarts with backoff |
| `bar.follow(cmd, { init, parse, linger })` | Signal of a long-running child's latest line, parsed; runs only while read (and `linger` s after), restarts with backoff |
| `bar.socket(path, { framing, on_open, on_message, on_close })` | Unix socket client, `'lines'` or `'json'`; `{ send, connected, close }`; reconnects |
| `bar.watch.file(path, { format, pick })` | Signal of a file's contents (`'text'`, `'lines'`, `'json'`), re-read on save; `null` while missing |
| `await bar.read(path, { format, pick })` | A file's contents once, in `watch.file`'s formats, read on the pool; `null` when missing. For `/proc` and `/sys`, which never signal a save |

`parse` is `'text'` (the default), `'json'`, `'lines'` (non-empty ones), `'number'` or a function
of the text; a poll takes `parse` or `pick`, not both. A line `bar.follow` can't parse is logged
and skipped. `bar.follow` is for state (the latest message wins), `bar.process` for events.

Streams are callbacks, not signals, so no message is dropped in a flush. Rust reads and splits
lines and hands JS each read's lines as one batch. Backoff doubles from 0.5 s to 30 s and resets
after 10 s up.

### Reducing large results

`pick` is a jq program (`jaq`) run on the pool on the parsed payload, so only the small result
reaches JS (a 4.8 MB response takes 25 ms to `JSON.parse` on the main thread). Taken by `bar.http`,
`bar.exec`, `bar.watch.file` and `bar.read` with `'json'`, and `bus.objects`; not by streams. It
must produce exactly one output. Use it only when it shrinks the data. `http.json` and `exec.json`
resolve with its result.

```js
const rows = yield bar.http.json(GITHUB, { pick: '[.[] | { id, title: .subject.title }]' });
```

## D-Bus

`await bar.dbus.system.proxy(name, { path, iface })` (or `.session`) introspects the object on its
first call or set, so calls need no signatures: plain values are sent as the types it declares
(a `v` argument takes the type its JSON has). `path` and `iface` default from `name`
(`org.freedesktop.UPower` → `/org/freedesktop/UPower`). A proxy never starts the daemon; its
properties are empty while the name has no owner and come back with it.

| API | What it does |
| --- | --- |
| `p.prop(name)` | Signal, kept current, `null` while unset; writable ones take `await .set(v)` |
| `await p.call(method, ...args)` | Its value; an array for several, `undefined` for none |
| `p.on(signal, fn)` | `fn(...args)` until the owner is disposed |
| `bus.watch_name(name)` | Signal: the name has an owner |
| `bus.objects(name, path, { pick })` | Signal of the ObjectManager tree at `path`, `null` until known |

Values arrive as JSON would carry them: object paths and signatures as strings, tuples as arrays,
dictionaries as objects, variants unboxed. The tree is
`{ [object path]: { [interface]: { [property]: value } } }`, or what the jq program `pick` makes
of it; a pick that fails is reported and the signal keeps its last value.

```js
const upower = yield bar.dbus.system.proxy('org.freedesktop.UPower');
const on_battery = upower.prop('OnBattery');
const devices = bar.dbus.system.objects('org.bluez', '/', {
    pick: 'map_values(.["org.bluez.Device1"] // empty | { name: .Alias, on: .Connected })',
});
```

## Secrets

`await bar.secret(name)` reads the keyring (`{ application: 'lunebar', name }`), then the config
folder's `secrets/<name>`, without its last line break; a file group or others can access is
refused. It resolves `null` when neither has it. A name is one path component. Never logged, and
never in an error. The keyring lookup waits up to 2 minutes, for an unlock prompt; a keyring that
fails or isn't running falls through to the file, and with no file it rejects (the secret may be
in the keyring). `lunebar secret set <name>` stores one from stdin, `clear` removes it, and a
running bar then reloads to read it again; items stored
with `secret-tool store application lunebar name <name>` work too. `lunebar --test` and
`lunebar check` read only files.

## Services in JS

**Rust services** (`svc.audio`, `network`, `bluetooth`, `battery`, `power`, `media`,
`compositor`, `system`, `brightness`, `location`, `tray`; [services.md](services.md#per-service))
are wrapped per runtime from their field table:

- Each field is a signal; writable fields are writable signals that move when the daemon confirms.
- A list is a signal of an array of live items; one object per `id`, so `w.each` keeps rows.
- Constant fields (`item.id`) are plain values; records are frozen objects.
- Methods are forwarded; operations whose outcome matters return Promises.
- `svc.media.on('seeked', fn)` subscribes to events under the current owner.

`w.each` passes a live item as it is, and a plain object as a set of field signals.

**Custom services** (planned, #205): `bar.service(name, setup)` follows the same lifecycle as built-ins.

```js
export default bar.service('weather', ({ available, feed, family }) => {
    const current = bar.poll('10m', () => bar.http.json(NOW_URL));
    const live = feed('alerts', ({ ready }) => {
        bar.ws(ALERTS_URL, { on_message: msg => {
            for (const a of msg.new) issued.emit(a);   // happened: an event
            alerts.set(msg.active);                    // is: state
            ready();
        } });
    });
    const alerts = live.state([]);
    const issued = live.event('issued');
    const forecast = family(city => bar.poll('1h', () =>
        bar.http.json(FORECAST_URL, { query: { city } })));
    return { current, alerts, forecast, refresh: () => current.refresh() };
});
```

- `setup` runs once, on first access, under an owner that lives for the process. It only declares;
  work starts when read. `name` is unique `snake_case`.
- `available` is a writable signal, `true` by default.
- `feed(name, start, { linger })`: work producing several signals. `f.state(init)` makes its
  signals; `start({ ready })` runs while any has a subscriber, stopped `linger` s (default 10)
  after. `await f.use()` runs it for one linger period, for methods.
- `f.event(name)` returns an emitter; handlers via `svc.<name>.on` keep the feed running.
- `family(make, { linger })`: one signal per key, made under the service's owner, dropped when unread.
- `when_held(key, fn)` runs `fn` while a `hold(key)` exists, for intents no read implies.

Built-in widgets read services only through these shapes, so `w.battery({ source })` takes any
object with the same signals.
