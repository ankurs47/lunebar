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

A poll, async derive or source made without `init` is **pending** until its first value.

- `.map`, `bar.derive` and `fields()` of a pending signal are pending; their function isn't run.
- A label, icon or prop whose value is pending shows nothing (an empty label, no icon, the prop's
  default).
- Every signal has `.pending`, a boolean signal: "Loading…" is a widget (`w.show(s.pending,
  'Loading…')`), since GTK CSS can't insert text.
- `init` gives a starting value instead, for a fallback that should show meanwhile (the taskbar's
  app lookup shows the app id until the name arrives).
- A poll's first run is at once when it starts; `align` shifts only later runs.
- Service fields are pending until the service's first snapshot.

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

`bar.derive(fn, { init })` where `fn` may be a generator:

- Tracks what it reads before its first `yield`; a change cancels the running run (calls aborted,
  `finally` runs) and starts a fresh one.
- Its value is the generator's return. A failure keeps the last value and sets `.error`; the next
  success clears it.
- Has `.pending`, `.error` and `.updated` as polls do.
- A non-generator `fn` returning a Promise stays an error, reported at the line that made it.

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

`bar.action(fn)`: a callable that runs `fn` (a generator or Promise-returning function) with the
arguments it's called with.

- `.running` (boolean signal) and `.error` (the last run's error, or `null`).
- A call while running is ignored; a new call clears `.error`.
- Owned where it's made: made in a `w.each` row, its state is per row; closing the dropdown it was
  made in aborts it. One that must outlive its dropdown is made at the top level.
- Docs patterns: prefer a service's own busy state for the spinner and the action for its error;
  a hold made in a `w.show` branch's component lasts while the branch is shown.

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
- **`status: signal`** (common prop) on anything with `.error`: `.pending` before the first value,
  `.stale` while the last run failed, and "Update failed 12 min ago: <reason>" appended to the
  tooltip [B]. On a dropdown's content it also puts a "Loading…" line at the top while pending
  and an "Update failed: <reason>" line while stale; both are classed (`.status_line`) for CSS.
- **Commands may hold signals and functions,** read when run: `on_click: ['xdg-open', q.url]`
  [item 10].
- **Handlers get the widget last:** `on_click: (self) => self.dropdown.open()`, with
  `self.dropdown.open()` and `.close()`; replaces the internal `with_opener` [J1].
- **Box spacing defaults from the theme** (`border-spacing` in `base.css`); `spacing` overrides
  [Q2].

### Inputs [M1, M2]

- `w.slider`, `w.switch` (and later `w.entry`) set a writable value by default, as `w.toggle` and
  `w.cycle` do.
- A slider ignores updates to its value while dragged; `live: false` sets once on release.
- `step` on `w.meter` and `w.slider`: scrolling steps a writable value within `0..max`, snapping to
  multiples of the step.

### Lists and grids [Q1, J2, I]

- `w.each` keys by `id`; plain objects without one, and numbers, by index; strings by value. A
  key function gets `(item, index)`. widgets.md: a key covers whatever decides a row's shape.
- `w.each` inside `w.grid` places its rows as cells in order; a row may return an array, flattened
  into cells; nested ranges keep positions across inserts and removals. An empty cell is a real
  widget (`w.label('')`).
- **Facts in a grid come from a derive that leaves out missing ones,** since a hidden cell shifts
  every cell after it. `w.fact`'s own hiding is for boxes.

  ```js
  const facts = derive(() => [['TCTL', tctl_text.get()], ['VCORE', vcore_text.get()]].filter(([, v]) => v));
  w.grid(w.each(facts, ([caption, value]) => [caption, value], { key: ([caption]) => caption }), { columns: 2 })
  ```

### Parts [T]

Exported from `w`, built from primitives, styled once in `base.css`:

| Part | What it is |
| --- | --- |
| `w.header(title, { subtitle, pill, icon, trailing })` | A dropdown's title row |
| `w.section(title, children)` | A captioned tile |
| `w.fact(caption, value)` | A labelled line; hides whole when `value` hides |
| `w.stat(caption, value, { progress, chart, subtitle })` | A headline value with a bar or sparkline |
| `w.item({ icon, title, subtitle, trailing, busy, error, on_click })` | A list row with a spinner while busy and an error line |
| `w.level(value, { icon, name, muted, max })` | Mute chip, name over slider, percent |
| `w.choices(value, options, { names, icons })` | A segmented picker setting a writable value |
| `w.list(items, row, { empty, status })` | `w.each` with an empty placeholder and loading and error lines |

### Later

`w.canvas` for shapes the primitives can't draw (a split bar, a range with a dot, a pace tick, a
span on a shared scale) [S4]. Collapse's compact forms are #207.

## 9. Dropdowns and capabilities

- An anchor hidden while its own dropdown is open stays shown until the dropdown closes.
- `caps.window_workspaces`: the backend reports `window.workspace` [K].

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

- `options` maps each option to a check from **`bar.check`** (`number`, `boolean`, `string`,
  `callback`, `command`, `one_of(...)`, `list_of(check)`, `record_of(check)`); unknown options get
  "did you mean".
- The result is `(options) => blueprint` taking its options and the common props; a common prop
  given replaces the widget's own, `class` adds; the type is its class and default `name`.
- `render(options, { output, bar })` returns a blueprint. Availability (`service`, `caps`) is the
  render's own `w.show`, not a field.
- Built-ins keep a `source` option to take a fake service in tests.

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

1. "No value": pending, `null` for services, `bar.secret`'s `null`, the service conventions.
2. Async: async derive, poll tracking, `bar.action`, error classes and `reason`, `ExecError`,
   `ws.wait` and `unsubscribe`.
3. `status:` and `.updated`.
4. Silent mistakes: unknown options everywhere, checks at the call, plain-text tooltips,
   `format.time`, `caps.window_workspaces`.
5. Consistency: reactive arguments, inputs write back with writable `fields()`, `self.dropdown`,
   the anchor rule, hiding empty children, class lists, commands with live parts, `w.each` keys.
6. `w.define` and `bar.check`, then the import-boundary test, then the parts.
7. Port the built-ins, one PR each, the allow-list shrinking.
8. Polish: `http.json`/`text`, `exec.json`, `bar.read`, `step`, `linger`, grids, theme spacing,
   `format` additions, stream naming.
9. Docs (section 10).

Each step comes with tests, as AGENTS.md requires; a built-in's port keeps its existing tests and
its weak-reference and live-count checks.
