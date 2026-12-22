# Host protocol

The rules the host (Rust) keeps with the JS layer, and with what is outside the process: how and
when JS runs, what crosses the boundary, how calls report later and end, how handles are freed,
how modules resolve, the IPC socket, and the CSS nodes themes rely on.
`js/lunebar/generated/host_functions.d.ts`
gives the types; this file gives the behavior. How the Rust side is built is in
[architecture.md](architecture.md#the-bridge).

## Decisions

- **One way in, one way out.** JS reaches Rust only through the host functions on `__host`; Rust
  reaches JS only through the one `dispatch(id, kind, payload)` JS saved with `set_dispatch`.
  `host.js` takes `__host` off the global object when it loads, before any config module runs,
  so config code never sees it.
- **Plain values only.** What crosses is null, a boolean, a number, a string, an array or a plain
  object. Widgets, streams, timers, tokens and callbacks cross as `u32` ids.
- **Rust never waits on JS, and JS never waits on Rust.** A host function returns at once, or
  answers later through a callback.
- **No re-entry.** A delivery that arrives while JS runs is queued and runs before the host
  function returns. An entry never runs inside another.
- **Every entry settles.** One entry runs its call, then promise jobs and queued deliveries until
  both are empty. A frame never shows half an update.
- **Every entry is bounded.** After 5 s it is interrupted with an error JS can't catch.
- **Everything ends with its owner.** Every handle is freed by its owner or at shutdown. Every
  call that waits takes its owner's token and has a timeout.
- **The JS suite is the conformance test.** `tests/js/` checks these rules through
  `lunebar --test` (below).

## The host object

`__host` holds every host function by name. The engine adds two of its own: `set_dispatch(fn)`
(the one JS value Rust keeps) and `gc()` (for tests that check freeing with a `WeakRef`). The
bridge, the app and test mode register the rest:

| Who | Registered | Present in |
| --- | --- | --- |
| The engine | `set_dispatch`, `gc` | Every runtime |
| The bridge (`src/bridge/`) | Runtime, time, I/O, D-Bus, services, widgets, icons, IPC | Every runtime |
| The app (`app/host.rs`) | `place_bars`, `set_bars`, `set_content`, `set_styles`, `config_loaded`, `config_failed`, `is_reload` | The bar only, not `lunebar --test` or `lunebar check` |
| Test mode (`src/test_host/`) | Fakes, inspection, files, local servers | `lunebar --test` only |

`contract/host.json` declares every host function once (group, kind, arguments, result, events),
including the test hooks, versioned by `contract/VERSION`. `tools/schema/host.py` generates
`js/lunebar/generated/host_functions.d.ts` from it, and `hosts/rust/build.rs` (`hosts/rust/build/host.rs`)
generates the Rust argument parsing and typed registration traits; a test (`app/host.rs`) checks
that every schema function is registered.

**Pending runtimes.** While a reload is being tried, `set_bars` and `set_content` from the new
runtime do nothing and return null. That runtime may only report how loading went
(`config_loaded`, `config_failed`) until it is accepted
([architecture.md](architecture.md#reload-and-errors)).

## Values

| JS | Host (`Value`) | Back to JS |
| --- | --- | --- |
| `null`, `undefined` | `Null` | `null` |
| boolean | `Bool` | boolean |
| a number QuickJS holds as an int (32 bits) | `Int` | number |
| any other number | `Float` | number |
| string | `String` (UTF-8) | string |
| array | `Array` | array |
| other object | `Object`: own enumerable string keys, in order | plain object |

- A function, symbol or BigInt can't cross. Neither can a value nested more than 64 deep (or a
  cycle). Each is an `Invalid` error naming the host function.
- An object crosses as its own enumerable string-keyed properties: prototypes and non-enumerable
  properties don't cross, so a `Map` or `Date` becomes `{}`.
- JS has one number type, so a host function reading a whole number takes `Int`, or a `Float` with
  no fraction inside the `i64` range (`3.0` is `3`, `3.5` is an error). An `Int` beyond the `i32`
  range reaches JS as a float, exact up to 2^53.
- A missing argument reads as `Null`, so trailing optional arguments can be left off.
- **Large JSON values.** D-Bus values, picked output and a proxy's properties are parsed directly
  inside the JS engine (`Value::Json` → QuickJS `JSON.parse`), so JS receives normal values without
  wrapper types or a JS-side `parse_json`.
- **Handles** are `u32` ids from 1 up; 0 means none (no widget to place after, no owner).

## Errors

A host function that fails throws at once; a call that answers later answers `err`. Both carry an
`ErrorKind`, which JS sees as the error's `name`:

| Kind | Meaning | JS `name` | Message |
| --- | --- | --- | --- |
| `Invalid` | Lunebar's own JS passed something wrong | `TypeError` | Prefixed with the function: `http: argument 1: expected a string, got null` |
| `Usage` | The config used an API wrongly | `TypeError` | Says what, for the config: `compositor: toggle_overview needs caps.overview` |
| `Failed` | An operation failed: I/O, a daemon, a parse | `Error` | Says what failed |
| `Cancelled` | The call's owner went first | `AbortError` | `cancelled` |
| `Pick` | A `pick` program failed to compile or run | `PickError` | jq's message |

- A thrown error is a real `TypeError` or an `Error` with that `name`. Throws never carry
  `Cancelled` or `Pick`, since only waits fail that way.
- An `err` payload is `{ name, message, reason }`. `reason` is a short text to show ("Secrets",
  "Cancelled"), the capitalized message when none is given. `host.js`'s `host_error` makes the
  right class (`AbortError`, `PickError`, `TypeError`, else `Error`), so `instanceof` works on
  everything the host sends.

## Entries and the dispatch model

An **entry** is one call from Rust into JS: importing a module, or dispatching one delivery.

1. The host marks JS as running and starts the entry's 5 s clock.
2. It runs the call.
3. It **settles**: it drains promise jobs, then runs the deliveries queued meanwhile, and repeats
   until both are empty.
4. It clears the running mark and the clock. A panic clears them too.
5. It reports the rejections that are still unhandled.

**Deliveries.** Rust reports to JS with a delivery, `(callback, kind, payload)`. When JS isn't
running, the delivery is an entry of its own. When JS is running, it is queued. GTK emits some
signals inside a call (`set_text`, `emit_clicked`), so a host function may cause one. Queued
deliveries run in order:

- before the host function that caused them returns, so JS sees the signal's effect when the
  call returns. Promise jobs wait for the end of the entry, as in any JS turn;
- and at the end of the entry, between drains of the job queue.

After shutdown, deliveries are dropped.

**Errors JS doesn't catch** are logged under the `config` source with the top frame's `file:line`:

| What | Logged as | When |
| --- | --- | --- |
| A dispatched callback threw | `a callback threw` | At once; the entry goes on |
| A promise job threw | `a promise job threw` | At once; the drain goes on |
| A promise rejected with no handler | `a promise nobody handled rejected` | After the entry, if still unhandled then |

**Imports.** `import(specifier)` is an entry. It fails if the module can't be resolved, can't be
loaded or throws. It also fails if its evaluation promise is rejected by the end of the entry; that
rejection is then not reported again as unhandled. Top-level awaits may still be pending when the
import returns.

**The entry limit.** Past 5 s (`ENTRY_LIMIT`), QuickJS's interrupt handler stops the entry with an
error JS can't catch, reported like any other error from that entry. The stack is limited to
4 MiB, so deep recursion throws an exception rather than crashing. The watchdog that logs slow
callbacks is planned ([diagnostics.md](diagnostics.md)).

## Calls that report later

A host function that answers later is one of two kinds. Each takes trailing ids after its own
arguments, and each answers on a callback JS registered:

| Kind | Called as | Returns | Callback gets |
| --- | --- | --- | --- |
| Request | `name(...args, token, callback)` | `null` | `ok` with the result, or `err`; once |
| Subscription | `name(...args, callback)` | the handle | its events (async-opening streams emit `ready` once open, or `err` if opening failed) |

- **Arguments are checked first.** A wrong argument throws at the call; no callback is reached.
- **The token** is the owner's cancel token, a handle. Token 0 means no owner. A token that was
  freed counts as canceled, so the call ends at once. Canceling the token (its owner was disposed,
  or an effect re-ran) drops the call: the GIO operation is canceled, and the answer is
  `err` `AbortError`. JS has already rejected with its own `AbortError` and forgotten the callback,
  so that answer goes nowhere.
- **A request** holds a handle of kind `tasks` while it runs, freed when it answers.
- **An async-opening subscription** (`dbus_proxy`, `dbus_watch_name`, `dbus_objects`, `socket`,
  `websocket`) returns its handle id at once, holding a pending `tasks` handle until open. Its
  events may reach the callback before `ready` (a D-Bus proxy's first `properties`). Freeing the
  handle while it opens cancels the open; if opening fails, the host forgets the handle and sends
  `err`; once open, the opened resource replaces the handle and `ready` is sent.
- **`ended` comes last.** A handle that ends by itself (a stream closing, a timer firing) reports
  `ended` as its last event. The host has already forgotten the handle by then, so freeing it
  afterwards does nothing. `host.js` forgets the callback on `ended` (and on `err` for a failed
  open).
- **Events** are `[kind, payload]` pairs, declared per function as a union in
  `host_functions.d.ts`. A host function never reports a kind it doesn't declare.

`host.js` is the only code that calls these: `request(owner, name, ...args)` returns a Promise,
`open(owner, name, args, on_event)` wraps `subscribe` and returns a Promise of a `HostHandle`
resolved on `ready`, and `subscribe(owner, name, args, on_event)` returns a `HostHandle`. It is
also the only code that registers and forgets callbacks.

## Handles

- **One table, any kind.** Widgets, tokens, streams, timers, proxies, leases, subscriptions and
  running calls all live in one table. `free(id)` stops any of them by dropping what it holds: a
  timer removes its source, a widget leaves its parent, a token cancels, a lease releases its feed.
- **Freeing is idempotent.** An unknown or already freed id is no error. `get` on a freed widget
  reads null; `place` and `remove` with one do nothing.
- **Owners free.** The JS owner tree frees what it made when it is disposed. A `HostHandle` is
  freed with its owner or by `close()`, once.
- **Shutdown** drops `dispatch` and the queued deliveries first, so freeing widgets reaches no JS.
  Then it frees every handle, then drops the runtime. JS may shut its own runtime down (a config
  that exits); the engine goes when that entry returns.
- **Counting.** `handle_counts()` gives the live handles by kind. Leak tests check it, along with
  `host.js`'s `callback_count()`.

## Timeouts

Every wait has a limit, and it ends with its owner as well:

| Wait | Limit |
| --- | --- |
| One JS entry | 5 s, then interrupted |
| The config's default export (`load.js`) | 10 s |
| `bar.http` | 10 s by default, the request's `timeout` |
| D-Bus calls (`dbus_call`, `dbus_set`, service backends) | 5 s; Bluetooth pairing and connecting 60 s |
| Opening a D-Bus proxy or object tree | 10 s |
| Connecting a Unix socket or WebSocket | 10 s; a WebSocket's pong 10 s |
| A keyring lookup (`secret`) | 120 s, as the keyring may prompt |
| An IPC handler or built-in command answering (`ipc_reply`) | 10 s |
| The compositor starting, the Wayland globals probe | 5 s each |
| An audio request | 5 s |
| Hyprland and Sway IPC replies | 2 s |

The IPC socket's own limits are below.

## Modules and embedded assets

| Specifier | Resolves to |
| --- | --- |
| `lunebar` | `lunebar:/lunebar/index.js`, the layer |
| `lunebar:/<path>` | The embedded file `js/<path>`, normalized |
| `file:///...` | Its path, percent-decoded; a malformed escape or non-UTF-8 path is an error |
| `/abs/path.js` | That path, normalized |
| `./x.js`, `../x.js` | Against the importer's folder, keeping a built-in importer's `lunebar:/` |
| Any other bare name | An error: imports are relative, absolute, or `lunebar` |

- Normalizing removes `.` and `..` segments and repeated slashes.
- Built-ins come from a table `build.rs` makes from `js/` (`.js`, `.mjs`) and `data/` (`.css`),
  embedded with `include_str!`: `js/lunebar/index.js` is `lunebar/index.js`,
  `data/style/base.css` is `data/style/base.css`. Icons are a GResource.
- The loader records each config file it reads, once, in order. Those files, `init.js` (even when
  missing) and the files JS tracked with `track_module` are what reload watches.

## Entry points

| Entry | Runs | Ends |
| --- | --- | --- |
| The bar | `lunebar:/lunebar/runtime/boot.js` ([architecture.md](architecture.md#boot-and-bars)) | `exit(code)` quits the app |
| `lunebar check <dir>` | `lunebar:/lunebar/runtime/check_main.js`, no GTK, no bars | With the status of the first `exit(code)` |
| `lunebar --test <file>` | `lunebar:/lunebar/runtime/test_main.js`, which imports `<file>`; GTK only with a display | With the status of the first `exit(code)`; 1 if the entry fails to load |

In `lunebar --test` the config folder is the test file's folder, and no compositor, cache or
keyring is started. `info().test_file` and `info().display` tell the module where it runs. A
widget test without a display exits 77 (skipped). The standalone runner (`tests/js/run.py
<binary>`) treats 0 as passed, 77 as skipped, a logged `a promise job threw` as failed, and kills
a run after 60 s. The test entry refuses a live display (`src/cli/headless.rs`), so tests run in
headless Sway (`tools/bench/run.sh`).

## Services

A built-in service crosses as data
([architecture.md](architecture.md#service-base), [services.md](services.md)):

- Each service's shape (fields, kinds `constant | value | list | item | record`, feeds,
  writability, item/record shapes, methods, holds and method options) lives in
  `contract/services.json`. Rust builds its tables from it (`hosts/rust/build.rs`), and JS reads its
  generated tables (`js/lunebar/generated/service_tables.js`) and types
  (`js/lunebar/generated/service_types.d.ts`).
- `service_state(name)` gives `{ values, ready }`, values only; `values` are neutral until
  `ready`.
- `service_open(name)` reports each snapshot's changes as one `update`, `{ lists, values }`.
  `lists` come first, each `{ field, add, update, remove, order }`, matched by `id`; JS applies
  them in one reactive batch, then the values. The first publish is always sent.
- `service_acquire(name, feed)` returns a lease handle that runs the feed until freed.
  `service_touch` runs it for one linger period.
- Calls and writes are by name. `service_call` answers at once; `service_call_async` is a
  request. A wrong name is `Invalid`; the config's wrong use of a method is `Usage`.
- `service_configure(name, options)` applies `services.<name>` options, or all built-in services at
  once when `name` is `null` (omitted services return to defaults; unknown keys fail with `Usage`).
  `caps()` returns compositor capabilities as a plain object of booleans.

## IPC wire protocol

`lunebar msg` and anything else reach a running bar through a Unix socket
([ipc.md](ipc.md)):

- The socket is `$XDG_RUNTIME_DIR/lunebar/<display>.sock` (the folder 0700, the socket 0600), with
  `<display>.lock` beside it; `LUNEBAR_SOCKET` overrides both. `<display>` is
  `WAYLAND_DISPLAY`'s file name.
- One request and one reply per connection, each a JSON object on one line.
- A request is `{"command": string, "args": [...], "options": {...}}`. `args` and `options`
  default to empty; an unknown field is an error.
- A reply is `{"ok": true, "result": ...}` or `{"ok": false, "error": string}`.
- The bar reads a request for 1 s, capped at 64 KiB. It answers within 10 s and gives up writing
  after 5 s. The client waits 5 s to write and 15 s for the reply.
- JSON numbers become `Int` when they fit an `i64`, else `Float`. A non-finite `Float` goes out as
  `null`.
- `call` reaches a `bar.ipc.on` handler and `open`, `close` and `toggle` the dropdown commands, as
  an `ipc_on` or `ipc_command` subscription's `call` event, `{ request, args }`. JS answers with
  `ipc_reply(request, ok, value)`.

## CSS nodes

Themes rely on the node tree and the stable classes, which are the docs site's reference
([docs/theming.html](../theming.html#classes)). What the host fixes:

- Each bar is a layer-shell `window` with the classes `bar`, the bar's name, `position-top` or
  `position-bottom`, and its `class`, added to GTK's own. The idle-inhibitor surface for
  `svc.power.stay_awake` is a `window.stay_awake`.
- `widget(type)` makes a GTK widget, so a primitive's node name is GTK's: `box`, `label`,
  `button`, `image`, `picture`, `popover`, `scrolledwindow`, `grid`, `flowbox`, `overlay`,
  `stack`, `revealer`, `separator`, `levelbar`, `spinner`, `scale`, `switch`, `entry`;
  `center_box` is a `box`. `graph` is Lunebar's own widget, with the node name `graph`. An unknown
  type is `Invalid`.
- Every other class comes from the JS layer through `classes(widget, add, remove)`: the bar's
  `box.bar_root` (a `GtkCenterBox`) holding `box.left`, `box.center` and `box.right`, `.module`,
  a dropdown's `popover.dropdown.<name>` over a `.dropdown_root`, and the props' classes.
- Classes are `snake_case`, but a closed-set prop's value is `<prop>-<value>`
  ([theming.md](theming.md)).
