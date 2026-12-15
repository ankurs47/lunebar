# Config API

The JS API config code is written against: a thin layer embedded in the binary
(`import { w, svc } from 'lunebar'`) over Rust host functions. It is config code's only way to the
system. This page writes `bar.x` for the export `x`. The reference lives on the docs site:
[docs/api.html](../api.html) (concepts and calls), [docs/widgets.html](../widgets.html)
(primitives), [docs/services.html](../services.html) and [docs/dropdowns.html](../dropdowns.html).

## Decisions

- **Least boilerplate wins.** Write the example first; if it needs a comment to explain
  boilerplate, the API is wrong.
- **One call shape: `name(content, options)`.** Content is what has no sensible default, in order;
  every other parameter goes in an options object last. No content inside options, no builders,
  setup objects or registration.
- **Options are checked** at every call that takes them, as `w.*` and the config are, including
  `bar.format.*`, `bar.dropdowns.*` and service methods (`network.join`): an unknown key or a
  value of the wrong type throws at the caller's line (`bar.socket: 'on_mesage' is not an option
  (did you mean 'on_message'?)`). An option left `undefined` counts as not given.
- **Bad arguments throw at the call; failures of the work reject.** Functions, signals, commands,
  durations and URLs are checked when the call is made, and the message starts with the call's
  name (`bar.exec: expected a command like ['foot'], got the string "ls"`), so it points at the
  user's line instead of surfacing later inside Lunebar.
- **Errors are classes, exported:** `bar.HttpError`, `bar.ExecError`, `bar.PickError` and
  `bar.AbortError` (a call canceled with its owner), matched with `instanceof`; a failed
  host call rejects with a real instance of its class. Each, and every host failure, carries
  `e.reason`: a short text to show beside the logged `message` (`'Secrets were required'` for
  `network: join: secrets were required`; stderr's last line for an `ExecError`).
- **Signals are typed by their value:** `Signal<T>`, `State<T>`, `Derive<T>` and `Source<T>` in
  JSDoc, so `bar.state(1)` is a `State<number>` and `.map(fn)` passes `fn` a number. A state that
  starts `null` and later holds something else names its type (`/** @type {State<X | null>} */`).
  The generated `lunebar.d.ts` types build on these, and type `bar.fields(s)` from `s`'s value type.
- **Streams share names:** `bar.socket`, `bar.process` and `bar.ws` deliver with `on_message`, and
  every handle they return (and `ws.subscribe`'s) stops with `close()`.
- **Plain values in and out:** strings, numbers, plain objects, arrays, Promises, signals. Never
  handles or wire types.
- **Cleanup is automatic** through owners; nothing a user starts needs a matching stop.
- **`snake_case` everywhere**, matching the Rust underneath; D-Bus names keep their own spelling.
- **Named exports, no default export.** `import * as bar from 'lunebar'` gives the whole API.
- **`w.*` returns blueprints**, built per mount. JSX and tagged templates were rejected.
- **Fine-grained signals** (alien-signals underneath): nothing is rebuilt or diffed.
- **"No value" has one representation per meaning:** not known yet is *pending*, a state of the
  signal; doesn't apply, or unset (a secret, a missing file), is `null`. `NaN` is never a value.
- **Code that waits more than once is a generator.** `async` loses the owner after the first
  `await`: JavaScript has no async context, and QuickJS-ng's promise hooks don't fire around
  `await` continuations, so owners can't be restored. `function*` + `yield` lets Lunebar resume
  the generator with the owner set, however many waits come first.
- Durations are seconds: a number or a string with a unit (`'500ms'`, `'5s'`, `'2m'`, `'1h'`).
- **A command is a plain array** wherever work is expected: `on_*` handlers spawn it, `bar.poll`
  and `bar.follow` run it, an action's `run` spawns it. A handler's command may hold
  signals and functions, read when it runs: `on_click: ['xdg-open', q.url]`.
- **Anything reactive takes a value, a signal or a function** (made into a derive): props,
  children, and helpers' arguments (`bar.levels(() => …)`, `bar.history`, `bar.fields`).
- **Common shapes get a call:** behavior widgets ([widgets.md](widgets.md#decisions)),
  `s.choose`/`s.toggle`, `bar.fields`, `bar.levels`, `bar.format`, named parsers.

## Planned, not exported yet

This document also designs calls that don't exist yet; importing one fails. Until they land:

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
