# Public JS API: spec

Status: proposed. The spec for #195 Part 2 and the findings from writing every built-in, and a
dozen user widgets (weather, stocks, GitHub, system monitor, Pi, Blocky, Home Assistant, music),
against the public API. The findings, with the code that led to each, are in the #195 comment;
letters in brackets (`[A]`) point there.

## Decisions

- **No backwards compatibility.** Lunebar has no users. Every call here may change or go
  outright: no shims, no deprecation period, no aliases for old names. Built-ins, tests, examples
  and docs move in the same change.
- **The built-ins are written in the public API.** A built-in imports only what config code can
  import from `'lunebar'`. What a built-in still needs and the API lacks is a gap in the API, not
  a reason for an internal helper.
- **"No value" has three meanings, each with one representation:** not known yet is *pending*;
  doesn't apply is `null`; unset (a secret, a missing file) is `null`. `NaN` is never a value.
- **Anything reactive takes a value, a signal or a function,** everywhere: props, children,
  helpers' arguments.
- **Async work is a generator or a Promise-returning function; its state is signals:** `.pending`,
  `.error`, `.updated` on what's polled or derived, `.running` and `.error` on what the user starts.
- **Bad arguments throw at the call with `bar.<name>:`; operational failures reject** with an
  exported error class carrying a short `reason` for display.
- **Common layouts are parts, styled by `base.css`,** so a user's dropdown matches the built-ins.
- When a part of this spec lands, the topic docs (api.md, widgets.md, dropdowns.md, services.md,
  builtins.md) take it over and this file loses the section.

## 1. Values

### Pending [A]

A signal is **pending** while it has no value yet. Pending is a state of the signal, never a
value a caller sees.

**What starts pending**

- A `bar.state()`, `bar.poll`, `bar.source`, async derive or `bar.follow` made without `init`.
- A service field, until the service's first snapshot.
- A derive whose latest computation read a pending signal (below), including `.map` and `fields()`.

A cell (state, source, poll, follow, service field) stops being pending at its first set and never
returns to it: a refresh, a failure or a stopped feed keeps the last value. A derive is pending
again whenever its latest computation reads a pending signal (a selected player switching to one
whose fields haven't arrived); it then holds no value.

**Reading**

| Read | While pending |
| --- | --- |
| `s.get()` inside a computation (a derive, a prop or child binding, an effect before its first `yield`, a poll or async derive before its first `yield`) | Throws `PENDING`, an internal non-`Error` object. The read has subscribed first, so the computation re-runs when `s` gets a value |
| `s.get()` anywhere else (handlers, timers, an effect after a `yield`) | `undefined` |
| `s.peek()` anywhere | `undefined`: it doesn't subscribe, so throwing would leave a computation pending for good |
| `s.pending.get()` | `true`; never pending itself |
| `await s.ready()` | Resolves at the first value (5 s timeout, as today) |

**Who catches `PENDING`**

- **A derive:** ends its computation pending, quietly: no report, no `.error`, the function's
  remaining code not run. `.map(fn)` thus never calls `fn` with a missing value.
- **A prop or child binding:** applies the prop's empty value: `''` for text, no icon, no
  tooltip, the prop's default for others (as if not given). A signal child hides (as L3).
- **`w.show(when, …)` and `w.match(value, …)`:** show neither branch nor fallback while their
  signal is pending: the fallback means false, not unknown.
- **`w.each(items, …)`:** no rows.
- **An effect, poll or async derive:** a run that hits a pending read before its first `yield`
  ends quietly and re-runs when the value arrives; a poll or async derive stays pending, with no
  `.error`.
- Anything else catching it (user code with `try { … } catch {}` around a read) swallows the
  wait: docs say not to catch everything around reads.

`PENDING` never reaches alien-signals, `report()`, `w.errors` or the log.

**`.pending`**

Every signal has `.pending`, a boolean derive made on first access: `true` while a read of the
signal would throw `PENDING`. For "Loading…": `w.show(report.pending, 'Loading…')`.

**With errors and `status:`**

A poll or async derive whose first run fails stays pending and sets `.error`. `status:` gives three
classes: `.pending` (no value yet, no error), `.failed` (no value, last run failed) and `.stale`
(a value, last run failed).

**`init`**

`init` gives a starting value instead, for a fallback that should show meanwhile (the taskbar's app
lookup shows the app id until the name arrives). A signal with `init` is never pending.

**Polls:** the first run is at once when the poll starts; `align` shifts only later runs.

**Writable fields:** setting a field of a pending item through `fields()` is a no-op.

**Implementation notes**

- `Cell` gets a `pending` flag, set when made without `init` and cleared by the first `write`;
  `Cell.get()` throws `PENDING` when pending and a computation is running (`observer !== null`),
  after reading `this.cell()` so it subscribes.
- `Derive.compute()` catches `PENDING` before its error path: it marks the derive pending, clears
  its value and returns without reporting. `Derive.get()` rethrows `PENDING` to its own readers
  while pending.
- `bind()` (widgets/bind.js), `Effect`, and the generator runner (task.js) catch `PENDING`
  before `report()`.
- `.pending` is `new Derive(() => { try { this.get(); return false; } catch (e) { if (e === PENDING) return true; throw e; } })`,
  cached on the signal.

**Tests**

- A derive of a pending state doesn't call its function; it does once the state is set; its
  `.pending` goes `true` → `false`; nothing is logged.
- A label bound to a pending signal is `''`, then the value; a `w.show` on a pending signal shows
  neither branch.
- `get()` in a handler and `peek()` anywhere give `undefined` while pending.
- A poll with no `init` whose first run fails has `.pending` true and `.error` set; `status:` gives
  `.failed`; a later success gives neither.
- A derive that switches to reading a pending signal becomes pending again and holds no value.
- Freeing: a pending derive and its `.pending` drop with their owner (weak reference, live counts).

### `null` and `NaN` [M3]

- Service fields that don't apply are `null` (`battery.percent` without a battery, `strength` on a
  wired link, `time_to_empty` while charging). `NaN` goes from every service and from svc.js.
- `format.*` returns `''` for `null`; `bar.levels` already treats `null` as reaching no level.

### Service conventions (services.md)

- A writable service field ignores a set to its current value (removes `power_profile.js`'s
  `changing`; sliders and switches get it free).
- Sub-objects are live items: `svc.system.memory.percent` is a signal (#44).

## 2. Reactivity

### Async derive [C, item 9]

`bar.derive(fn, { init })` where `fn` may be a generator function. A plain `fn` is today's derive.

**Signature:** `derive<T>(fn: () => Generator<Promise<unknown>, T>, opts?: { init?: T, linger?: duration }): AsyncDerive<T>`.
`AsyncDerive<T>` is a `Derive<T>` with `.error` (a signal of the last run's error or `null`),
`.updated` (a signal of the last success's time in ms, pending until one) and `.refresh()`
(bound).

**Runs**

- Lazy, as derives are: it runs only while something reads it (or `linger` after the last reader
  goes; default 0), so an unread one starts no work.
- A run is a task owned by the derive: it starts when the derive gains its first reader, when
  something it read before its first `yield` changes, or on `refresh()`.
- Reads before the first `yield` are tracked; reads after are not. A pending read before the first
  `yield` ends the run quietly (section 1).
- A new run cancels the one in progress: its pending calls are aborted, its generator is ended with
  `return()` so `finally` blocks run, and nothing it would have set lands.
- The value is what the generator returns, compared with `Object.is` as a set is.
- A thrown error or a rejected `yield`: the value stays, `.error` is set and reported once per run
  of failures (as polls do); the next success clears `.error` and sets `.updated`.
- An `AbortError` from the run's own cancellation is neither an error nor reported.
- A plain `fn` that returns a Promise stays an error, reported at the line that made the derive.

**Tests:** re-runs on a tracked change and not on an untracked one; a change mid-run aborts the old
run (its `finally` runs, its result is dropped); a failure keeps the value and sets `.error`, a
success clears it; unread, it starts nothing; `refresh()` re-runs it; freeing drops its task.

### Polls

- **Track reads** like a derive [item 9]: a poll whose function reads `city.get()` re-runs when
  `city` changes, as well as on its interval.
- **`.updated`**: a signal of the last successful run's time in ms, or pending [B].
- **`.refresh` is bound**, so `on_click: report.refresh` works [Q4].
- **`linger`** keeps a poll's last result and stops its runs that long after its last reader goes,
  as sources do [G]. Default 0.

### `fields(signal)` [E, item 11]

- Explicit and one level deep; nested values are `fields()` again. No automatic field signals on
  signals (they'd clash with `map`, `get`, `error`, `pending`). This replaces item 11's lazily
  nested row fields: `n.subject` in a `w.each` row is a signal, so `n.subject.title` would clash
  the same way; it's `fields(n.subject).title`.
- A field of a pending signal is pending.
- **A field holding a writable signal is writable:** `set` goes to the current item's signal, and
  is a no-op while the item is `null`. `fields(svc.media.player).shuffle` binds to a toggle.
- Typed from the signal's value type (with item 6), so editors know `weather.feels`.
- Docs: keep the poll, `fields()` its value (`fields(poll(...))` drops `.error` and `.refresh`).

### Reactive arguments [O]

`bar.levels`, `bar.history`, `bar.fields` and every other helper that takes a signal also take a
function (made into a derive) or a plain value, as props do.

### Types [item 6]

`Signal<T>`, `State<T>`, `Derive<T>`, `Source<T>`, `Poll<T>` are generic in JSDoc; `bar.state(init)`
gives `State<typeof init>`; service fields are typed. Before #95.

## 3. Actions [L1]

`bar.action(fn)`: a callable that runs `fn` with the arguments it's called with.

**Signature:** `action<A extends unknown[], T>(fn: (...args: A) => Generator<Promise<unknown>, T> | Promise<T> | T): Action<A, T>`.
`Action` is a function `(...args: A) => Promise<T | undefined>` with `.running` (a boolean signal,
`false` at first) and `.error` (a signal of the last run's error or `null`).

**Semantics**

- A call starts a run as a task of the owner current when the action was made, not of the caller:
  a click handler's call belongs to the row or dropdown that made the action.
- On start: `.error` is set to `null`, `.running` to `true`. On end, `.running` goes `false`; a
  failure sets `.error` (and logs it at debug level, not as a programming error); success leaves it
  `null`.
- The returned Promise resolves with the result, or with `undefined` on failure or abort: it never
  rejects, so a handler needn't catch.
- A call while running is ignored and resolves with `undefined` at once.
- The owner's disposal aborts a running run (an `AbortError`, neither `.error` nor logged).
- Usable as a handler: `on_click: join` calls it with the handler's arguments (`self` last, J1).
- An action made inside a dropdown dies with it; one that must outlive its dropdown is made at
  the top level or in the bar's component.
- Docs patterns: prefer a service's own busy state for the spinner and the action for its error;
  a hold made in a `w.show` branch's component lasts while the branch is shown.

**Tests:** `.running` goes `true` then `false`; a failure sets `.error` and the Promise resolves
`undefined`; a second call while running is ignored; the next call clears `.error`; disposing the
owner aborts the run without setting `.error`; freeing drops the action.

```js
const join = action(function* () { yield net.join(); });
w.item({ title: net.ssid, busy: join.running, error: join.error, on_click: join })
```

## 4. Concurrency (#204)

`bar.all` and `bar.race` as planned, plus `bar.all_settled(parts)`: `{ value }` or `{ error }` per
part once all finish; an abort still aborts the whole call.

## 5. Errors

- **Unknown options are errors with "did you mean"** at every public call taking options, not
  only widgets and the config [item 1].
- **Arguments are checked at the call** (functions, signals, commands, element types) and throw
  there with a `bar.<name>:` prefix [items 3, 4]. Operational failures reject.
- **Error classes are exported:** `HttpError`, `ExecError`, `AbortError`, `PickError`, and host
  errors are real instances (#193 item 3) [item 5].
- **`e.reason`**: a short display text beside `message` ("Secrets were required", not
  `network: AddAndActivateConnection: secrets were required`) [P].
- **`ExecError`**: `result.stderr` holds the last 4 KB of stderr (still logged); a missing program
  rejects with `result.status === 127` [R1, R2].
- **Made with no owner after load** (an `async` callback after its first `await`) is warned at the
  user's line once [item 2].
- `bar.secret(name)` resolves `null` when no keyring item or file exists, and rejects only on real
  failures [R4]. `lunebar secret set` and `clear` reload the running bar [U3].

## 6. Network, processes, files

| Call | Change |
| --- | --- |
| `bar.http.json(url, opts)`, `bar.http.text(url, opts)` | New: the parsed body or text; reject on non-2xx; `opts` as `request` [D] |
| `bar.exec.json(cmd, opts)` | New: stdout parsed as JSON [R3] |
| `bar.read(path, { format, pick })` | New: a one-shot read in `watch.file`'s formats, for `/proc` and `/sys` [S1] |
| `bar.socket`, `bar.process`, `bar.ws` | `on_message` on all three; `close()` on every handle (`process`'s `kill()` and `on_line` go) [item 7] |
| `ws.wait(match, { timeout })` | New: the first message `match` accepts, for auth in `on_open` [U1] |
| `bar.ws(url, { unsubscribe })` | New option: `(id) => msg`, sent when a subscription closes [U2] |

## 7. Formatting

- `format.time(when, strftime, { timezone })`: GLib strftime, localized; `when` is JS ms or a
  `'YYYY-MM-DD'` string read as that local date. QuickJS-ng has no `Intl` [N].
- `format.duration(s, { style: 'clock' })`: `3:45`, `1:02:03` [N2].
- `format.ago(ms, now)`: "3 h ago" [R6].

## 8. Widgets

### Children and props

- **A signal child whose value is `null`, `false` or `''` hides,** as a static `null` is skipped
  [L3]. `0` shows.
- **A function child stays a component,** called once per mount, whatever it returns. Text built
  from several signals is a `derive` child (`derive(() => `${a.get()} / ${b.get()}`)`); one syntax
  keeps one meaning.
- **`class` takes a list** of strings, string signals and condition objects [R5].
- **Tooltips are plain text;** `tooltip_markup` for markup [L2].
- **`status: signal`** (common prop) [B], specified below.
- **Commands may hold signals and functions,** read when run: `on_click: ['xdg-open', q.url]`
  [item 10].
- **Handlers get the widget last:** `on_click: (self) => self.dropdown.open()`, with
  `self.dropdown.open()` and `.close()`; replaces the internal `with_opener` [J1].
- **Box spacing defaults from the theme** (`border-spacing` in `base.css`); `spacing` overrides
  [Q2].

### `status:` [B]

**Accepts** a signal with `.error` and `.pending`: a poll, an async derive, a source, `bar.follow`,
or an action (where `.running` stands for pending). Anything else is an error at the call.

**Classes** on the widget, exactly one at a time or none:

| Class | When |
| --- | --- |
| `.pending` | No value yet and no error (an action: running) |
| `.failed` | No value and the last run failed |
| `.stale` | A value, and the last run failed |

**Tooltip:** while `.failed` or `.stale`, a line is appended after the widget's own tooltip (or
is the tooltip, without one): `Update failed <ago>: <reason>`, where `<ago>` is
`format.ago(failed_at, now)` (re-rendered each minute while shown) and `<reason>` is the error's
`reason` (P), else its `message`. An action's line has no `<ago>`: `Failed: <reason>`.

**On a dropdown's content** (the widget passed as `dropdown`, or the root of what a dropdown
function returns), `status:` also inserts, as the first children, a `w.label` with class
`.status_line` and `.pending` ("Loading…") while pending, or with `.status_line` and `.failed` or
`.stale` ("Update failed: <reason>") while either. Only on a container (`w.column`, `w.row`,
`w.list`); elsewhere it gives classes and the tooltip only.

**`w.list(items, row, { status })`** inserts the same lines above its rows, and its `empty` text
shows only when `status` has a value and `items` is empty.

**Tests:** each class at the right time and never two; the tooltip line and its reason; the
dropdown's lines appear and go; `w.list`'s empty text doesn't show while pending.

### Inputs [M1, M2]

- `w.slider`, `w.switch` (and later `w.entry`) set a writable value by default, as `w.toggle` and
  `w.cycle` do.
- A slider ignores updates to its value while dragged; `live: false` sets once on release.
- `step` on `w.meter` and `w.slider`: scrolling steps a writable value within `0..max`, snapping to
  multiples of the step.

### Lists and grids [Q1, J2, I]

- `w.each` keys by `id`; plain objects without one, and numbers, by index; strings by value. A
  key function gets `(item, index)`. widgets.md: a key covers whatever decides a row's shape.
- `w.each` inside `w.grid` already places its rows as cells in order and lays the cells out again
  on each change (grid.js `Cells` is a range host). New: a row may return an array, flattened into
  cells, including nested `w.each` ranges (a calendar week: its number plus seven days). An empty
  cell is a real widget (`w.label('')`).
- **Facts in a grid come from a derive that leaves out missing ones,** since a hidden cell shifts
  every cell after it. `w.fact`'s own hiding is for boxes.

  ```js
  const facts = derive(() => [['TCTL', tctl_text.get()], ['VCORE', vcore_text.get()]].filter(([, v]) => v));
  w.grid(w.each(facts, ([caption, value]) => [caption, value], { key: ([caption]) => caption }), { columns: 2 })
  ```

### Parts [T]

Exported from `w`, each written with `w.define` (section 11) from primitives, so each takes the
common props too and carries its type as a class. Every content argument and option is reactive
(a value, a signal or a function) unless marked fixed. Text arguments follow L3: one that hides
hides its label. `base.css` styles them with palette tokens (theming.md); the classes below are
the styling contract.

| Part | Tree | Classes |
| --- | --- | --- |
| `w.header(title, { subtitle, icon, pill, trailing })` | row: icon?, column(title label, subtitle label), pill label?, trailing? | `.header`; `.title`, `.subtitle`, `.pill` (a string-signal `pill` also adds its value as a class) |
| `w.section(title, children)` | column: caption label, ...children | `.section`, `.caption`; hides while every child is hidden, as `w.group` |
| `w.fact(caption, value)` | row: caption label (hexpand), value label | `.fact`, `.caption`, `.value`; the whole row hides while `value` hides |
| `w.stat(caption, value, { subtitle, progress, max, marks, chart, chart_kind })` | column: row(caption, value), subtitle?, `w.progress(progress, { max, marks })`?, `w.graph(chart, { kind: chart_kind })`? | `.stat`, `.caption`, `.value`, `.subtitle`; `progress` and `chart` are omitted when not given |
| `w.item({ icon, title, subtitle, trailing, busy, error, on_click, sensitive })` | column: button(row: icon?, column(title, subtitle?), spinner while `busy`, trailing?), error label? | `.item`; `.busy` while busy; `.error` on the error label. Insensitive while `busy` unless `sensitive` is given. `error` takes an error (shows its `reason`) or text |
| `w.level(value, { icon, name, muted, max, step })` | row: mute button(icon), column(name, `w.slider(value, { max })`), percent label | `.level`, `.muted` while muted. The mute button toggles a writable `muted`; the slider writes `value` (M1); `step` as M2; `max` default 100 |
| `w.choices(value, options, { names, icons })` | row (homogeneous) of buttons, one per option | `.choices`; `.choice` per button, `.active` on the current; the option's value as a class. A click sets a writable `value`; `names` and `icons` are objects or functions of the option |
| `w.list(items, row, { key, empty, status })` | status lines?, empty label?, `w.each(items, row, { key })` | `.list`; `.empty` on the placeholder; status lines as `status:` (above) |

Names: `title`, `caption`, `subtitle` are text; `icon` is an icon reference or a theme name;
`trailing` is any child.

**Tests** per part: its tree and classes; hiding (a `w.fact` with a hidden value, a `w.section`
with every child hidden); `w.item`'s spinner, insensitivity and error line; `w.level` and
`w.choices` writing back; `w.list`'s placeholder and status lines; freeing.

### Later

`w.canvas` for shapes the primitives can't draw (a split bar, a range with a dot, a pace tick, a
span on a shared scale) [S4]. Collapse's compact forms are #207.

## 9. Dropdowns and capabilities

- An anchor hidden while its own dropdown is open stays shown until the dropdown closes.
- `caps.window_workspaces`: the backend reports `window.workspace` [K].

## Host and Rust changes

Most of the spec is JS (`js/lunebar/`). These need the host, the services or the CLI; each host
change is declared in `js/lunebar/host_functions.d.ts` in the same PR, as AGENTS.md requires.

| Change | Where | Declaration |
| --- | --- | --- |
| Failures carry a display text | Every host error path; host.js gives the class (#193 item 3) | `Failure { name; message; reason: string }` |
| `ExecError` stderr | The `spawn` stream keeps the last 4 KB of stderr, still logging it | `StreamEnd { error; status; stderr: string }` |
| A missing program is 127 | `spawn`: a failure to start with `ENOENT` ends with `status: 127`, `stderr: '<program>: not found'`, `error: null` | as above |
| `bar.secret` gives `null` when unset | The `secret` request: no keyring item and no file is `ok null`; keyring failures and bad permissions stay `err` | `secret: { args: [name: string]; result: string \| null }` |
| `lunebar secret set`/`clear` reload | The CLI asks a running bar to reload over the IPC socket after storing (ipc.md) | none |
| Service fields `null`, not `NaN` | The battery, network and audio services' published values (and svc.js docs) | none |
| Service fields pending until the first snapshot | feed.js makes service sources without `init` | none (JS) |
| A writable field ignores a set to its current value | feed.js's setter compares before sending | none (JS) |
| `caps.window_workspaces` | Each compositor backend sets it where `window.workspace` is known | `Caps` gains the flag |
| `svc.tray` activation fallback | The tray service resolves `activate()` with `false` when the app has no primary action (libappindicator's `UnknownMethod`), so the built-in opens the menu | none |

Already there, so JS only: `bar.read` (the `read_file` request `watch.file` uses), `format.time`
(`format_time`; the JS side reads a `'YYYY-MM-DD'` string as local midnight before calling),
`ws.wait` and `unsubscribe` (ws.js), `http.json`/`text` and `exec.json`, grids filled by
`w.each`.

## 10. Docs

#195's Part 1 item 8 (docs showing calls that don't exist) is done: api.md lists planned calls
with their issues.

api.md and widgets.md gain: shape once, bind fields [F]; "`visible` hides, `w.show` stops" [S2];
store when, not how long [S3]; `.get()` everywhere, `.peek()` only to read without subscribing in a
computation [item 13]; the action patterns (section 3); keys and row shape (section 8).

## 11. Porting the built-ins

### The rule and its check

A file in `js/lunebar/builtins/` imports only from `../index.js` (the public API) and other
built-in files. A JS test lists each built-in's imports and fails on any other; it lands first,
with an allow-list that shrinks as built-ins move and is empty at the end.

### Defining a widget with options

`builtin({ type, options, service, render })` becomes public as **`w.define(type, { options,
render })`**, so users can share widgets with the same checks and common-prop handling as the
built-ins (rather than plain functions calling `bar.check` themselves, which would lose the
common-prop merge):

**Signature**

```ts
w.define<C, O>(type: string, spec: {
    content?: Check[];                       // checks for positional content arguments, in order
    options: Record<keyof O, Check>;         // the widget's own options
    fixed?: (keyof O)[];                     // options that must be plain values, not reactive
    render(content: C, options: O, mount: { output, bar }): Blueprint;
}): (...args: [...C, (O & CommonProps)?]) => Blueprint
```

- Follows `name(content, options)`: `w.battery({ warning })` has no content, `w.fact('CPU', cpu)`
  has two; the options object is always last and optional.
- `bar.check` is the check vocabulary: `number`, `boolean`, `string`, `callback`, `command`,
  `icon`, `signal`, `any`, `one_of(...values)`, `list_of(check)`, `record_of(check)`,
  `optional(check)`. A check is `(value) => null | 'what was expected'`, so user checks are plain
  functions.
- At the call: content and options are checked, unknown options get "did you mean", and errors
  point at the caller's line (`site.js::error_at`), prefixed `w.<type>:`. Reactive options are
  checked when they produce a value, as config.md says.
- Common props: given ones are applied to the rendered root, replacing the root's own, except
  `class`, which adds. The root gets `type` as a class; `name` defaults to `type`.
- `render` runs once per mount under the mount's owner, so it may make per-mount state; it returns
  one blueprint. Availability is part of the render (`w.show(svc.battery.available, …)`), so a
  widget whose service is missing builds nothing.
- Built-ins take a `source` option (a check `service_with(field)`) for a fake service in tests; it
  isn't part of `bar.check`.

**Tests:** content and option checks with "did you mean" at the caller's line; common props
replace and `class` adds; the type class and default name; per-mount state in `render`; a
`source` fake; freeing a mount drops what `render` made.

### Per built-in

| Built-in | Internal today | Public replacement |
| --- | --- | --- |
| all | `builtin()`, `checks.js`, `props.js::fixed` | `w.define`, `bar.check` |
| all with names in tooltips | `escape_markup` | plain-text tooltips |
| `w.tray`, `tray_menu` | `with_opener`; the `Pages` class; a composite `key` field; `report` and `is_abort` for the libappindicator fallback | `self.dropdown.open()`; an async derive per page with `.pending`/`.error`; a key function; the fallback moves into `svc.tray` |
| `w.workspaces` | `plain`, `scroll_sign`, `on_output`, the window map's "can't tell" `null` | live items to `format`; inline step; `caps.window_workspaces` |
| `w.focused_window`, `w.urgent` | `plain`, `escape_markup` | `fields(svc.compositor.focused_window)`; plain tooltips |
| `w.taskbar`, `app_menu` | `app_entry` (State + effect + cleanup); `then_close` | async derive with `init: null`; `bar.dropdown.close()`; `w.item`, `w.header` |
| `w.clock` | `host.format_time`, `host.real_us` | `format.time`, `Date.now()` |
| calendar (#48) | `w.calendar` over GtkCalendar | `w.grid` + `w.each`, first weekday from the locale |
| `w.volume`, `mixer` | `stepped`, `peek_of`, `level_row`, `on_change: v => level.set(v)`, `Number.isFinite` guards | `step`; `w.level`; inputs write back; `null` |
| `w.network`, its parts | `busy`/`errors`/`going` maps; `section`, `caption`, `field`, `error_label`; `reason`, `capitalised`; `on_toggle` setters | `bar.action`; `w.section`, `w.fact`, `w.item`; `e.reason`; inputs write back |
| `w.battery` | `Number.isFinite` guards; state class functions | `null`; a class list with `b.state` |
| `w.peripherals` | `levels(new Derive(...))` | `levels(() => ...)` |
| `w.power_profile` | `changing`; `profile_segments` | the service convention; `w.choices` |
| `w.bluetooth` (#42), `w.media` (#43), `w.system` (#44), `w.brightness` (#45) | not built | written in the public API from the start, using `bar.action`, writable `fields()`, `w.item`, `w.level`, `w.stat` |

`parts.js` goes: its pieces are T's parts, `e.reason` and plain functions in the built-ins that use
them.

## 12. Order

1. "No value": pending, `null` for services, `bar.secret`'s `null`, the service conventions
   (#209).
2. Async: async derive, poll tracking, `bar.action`, error classes and `reason`, `ExecError`,
   `ws.wait` and `unsubscribe` (#210).
3. `status:` and `.updated` (#211).
4. Silent mistakes: unknown options everywhere, checks at the call, plain-text tooltips,
   `format` additions, `caps.window_workspaces` (#212).
5. Consistency: reactive arguments, inputs write back with writable `fields()`, `step`,
   `self.dropdown`, the anchor rule, hiding empty children, class lists, commands with live parts,
   `w.each` keys (#213).
6. `w.define` and `bar.check`, then the import-boundary test, then the parts and array rows in
   grids (#214).
7. Port the built-ins, one PR each, the allow-list shrinking (#215).
8. Polish: `http.json`/`text`, `exec.json`, `bar.read`, stream naming, theme spacing, `lunebar
   secret` reloading (#216).
9. Docs (section 10), then this file goes (#217).

Each step comes with tests, as AGENTS.md requires; a built-in's port keeps its existing tests and
its weak-reference and live-count checks.
