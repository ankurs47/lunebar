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

Pending [A], `null` for what doesn't apply [M3], `bar.secret`'s `null` and the writable-field
convention landed in #209: api.md ("Pending", "Secrets") and services.md ("Conventions") hold
them; polls and async derives waiting on a pending read landed in #210 (api.md, "Pending"); a
signal child hiding while pending and `fields()` sets while pending in #213. Left for later steps:

- A prop with no empty value (a number, a boolean) takes its default rather than keeping what it
  shows.
- Sub-objects are live items: `svc.system.memory.percent` is a signal (#44).

## 2. Reactivity

Async derives [C, item 9] and polls that track their reads, with `.updated`, a bound `refresh`
and `linger` [B, G, Q4], landed in #210: api.md ("Async derives", "Time and polling") holds them.
`fields()` with writable fields [E, item 11] and reactive arguments [O] landed in #213 (api.md,
"Reactivity"). Left: `fields()` typed from the signal's value type (with item 6), and the docs
note to keep the poll and `fields()` its value (`fields(poll(...))` drops `.error` and
`.refresh`).

### Types [item 6]

`Signal<T>`, `State<T>`, `Derive<T>`, `Source<T>`, `Poll<T>` are generic in JSDoc; `bar.state(init)`
gives `State<typeof init>`; service fields are typed. Before #95.

## 3. Actions [L1]

`bar.action` landed in #210: api.md ("Actions") holds it.

## 4. Concurrency (#204)

`bar.all` and `bar.race` as planned, plus `bar.all_settled(parts)`: `{ value }` or `{ error }` per
part once all finish; an abort still aborts the whole call.

## 5. Errors

- Unknown options with "did you mean" at every call [item 1] and arguments checked at the call
  [items 3, 4] landed in #212: api.md ("Decisions") holds them.
- Exported error classes with host errors as real instances [item 5], `e.reason` [P] and
  `ExecError`'s stderr and status 127 [R1, R2] landed in #210: api.md ("Decisions", "Processes,
  sockets and files") holds them.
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

## 7. Formatting

`format.time` [N] and `format.duration`'s clock style [N2] landed in #212 (api.md, "Reactivity"),
with plain-text tooltips and `tooltip_markup` (widgets.md, "Common props").

## 8. Widgets

`status:` [B] and `format.ago` [R6] landed in #211: widgets.md ("Status") and api.md hold them.
Hiding empty signal children [L3], function children staying components, `class` lists [R5],
commands with live parts [item 10], handlers getting `self` [J1], inputs writing back with
`live: false` and `step` [M1, M2] and `w.each`'s index keys [Q1, J2] landed in #213: widgets.md
and api.md ("Widget syntax") hold them. `w.entry` (#70) will write back the same way. Array rows
in grids [I] and the parts [T] landed in #214: widgets.md ("Parts", and `w.each` in "Notes") holds
them.

### Children and props

- **Box spacing defaults from the theme** (`border-spacing` in `base.css`); `spacing` overrides
  [Q2].

### Later

`w.canvas` for shapes the primitives can't draw (a split bar, a range with a dot, a pace tick, a
span on a shared scale) [S4]. Collapse's compact forms are #207.

## 9. Dropdowns and capabilities

An anchor hidden by its own dropdown staying until it closes landed in #213 (dropdowns.md), and
`caps.window_workspaces` [K] in #212 (capabilities.md).

## Host and Rust changes

Most of the spec is JS (`js/lunebar/`). These need the host, the services or the CLI; each host
change is declared in `js/lunebar/host_functions.d.ts` in the same PR, as AGENTS.md requires.

| Change | Where | Declaration |
| --- | --- | --- |
| `lunebar secret set`/`clear` reload | The CLI asks a running bar to reload over the IPC socket after storing (ipc.md) | none |

Already there, so JS only: `bar.read` (the `read_file` request `watch.file` uses),
`http.json`/`text` and `exec.json`, grids filled by `w.each`.

## 10. Docs

#195's Part 1 item 8 (docs showing calls that don't exist) is done: api.md lists planned calls
with their issues.

api.md and widgets.md gain: shape once, bind fields [F]; "`visible` hides, `w.show` stops" [S2];
store when, not how long [S3]; `.get()` everywhere, `.peek()` only to read without subscribing in a
computation [item 13]; the action patterns (section 3); keys and row shape (section 8).

## 12. Order

1. "No value": pending, `null` for services, `bar.secret`'s `null`, the service conventions
   (#209).
2. Async: async derive, poll tracking, `bar.action`, error classes and `reason`, `ExecError`,
   `ws.wait` and `unsubscribe`, `.updated` (#210).
3. `status:` (#211).
4. Silent mistakes: unknown options everywhere, checks at the call, plain-text tooltips,
   `format` additions, `caps.window_workspaces` (#212).
5. Consistency: reactive arguments, inputs write back with writable `fields()`, `step`,
   `self.dropdown`, the anchor rule, hiding empty children, class lists, commands with live parts,
   `w.each` keys (#213).
6. `w.define` and `bar.check`, then the import-boundary test, then the parts and array rows in
   grids (#214).
7. Port the built-ins (#215): done; builtins.md holds the rule.
8. Polish: `http.json`/`text`, `exec.json`, `bar.read`, stream naming, theme spacing, `lunebar
   secret` reloading (#216).
9. Docs (section 10), then this file goes (#217).

Each step comes with tests, as AGENTS.md requires; a built-in's port keeps its existing tests and
its weak-reference and live-count checks.
