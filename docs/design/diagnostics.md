# Errors, logging and diagnostics

## Decisions

- **Programming errors are shown, operational failures are logged.** Exceptions, config and CSS
  errors go to `w.errors`; daemons going away, timeouts and I/O, D-Bus and HTTP errors are logged
  and reach widgets as data (`available`, a poll's `.error`).
- **One log stream:** stderr, or journald when stderr is the journal. Lunebar installs GLib's log
  writer, so GTK's messages go the same way. No log file.
- **Levels** `debug`/`info`/`warn`/`error`, default `info`, settable per source; precedence
  `msg log` > `--log-level` > `log_level`.
- **Repeats collapse** after five per site in 10 s.
- **`console` is the only JS logging API;** it adds `file:line`, source and widget.
- **Rust logs with `log` macros,** the service name as target; never `eprintln!` or `g_warning!`.
- **A failed edit sends one desktop notification** (`notify_errors: false` turns it off).
- **Slow callbacks:** 16 ms debug, 50 ms warn, 1 s stall, 5 s in JS interrupted. Fixed.

## The log

```
10:42:07.381 W config  widgets/github.js:12: rate limited, retrying in 60 s
```

Journal entries carry `PRIORITY`, `CODE_FILE`, `CODE_LINE`, `CODE_FUNC`, `GLIB_DOMAIN`,
`LUNEBAR_SOURCE` and `LUNEBAR_WIDGET`.

| Level | Used for |
| --- | --- |
| `error` | Programming errors; a config that fails to load |
| `warn` | Operational failures (once per streak, and on recovery); slow callbacks; library warnings |
| `info` | Startup, reload, bars mapped, services starting and stopping |
| `debug` | Feeds, IPC requests, D-Bus and HTTP calls, callbacks over one frame |

A level is one word or per source: `{ '*': 'info', network: 'debug' }` (flag form
`info,network=debug`). Sources: `core`, `config`, the backend name, or a service name.
`G_MESSAGES_DEBUG` still works for library domains. Library `info`/`debug` messages are hidden
unless their domain is named.

### From JS

QuickJS-ng has no `console`; Lunebar's (`js/lunebar/console.js`) formats as usual (`%s`, `%o`) and
adds `file:line` relative to the config folder, the source from the current owner (a
`bar.service('weather')` logs as `weather`, other config code as `config`), and the widget's
`name`. `console.log` is `info`; `trace`, `time`/`timeEnd` log at `debug`. `console.error` doesn't
add to the error widget. It reaches Rust through an undocumented `log` host function.

### From Rust

`log::warn!(target: "network", "can't connect: {e}")`; module-path targets count as `core`. One
`log::Log` in `src/log/` forwards to GLib's structured log. Tests check output with
`log::capture()`.

## The error widget

`w.errors` builds nothing while there are no errors; each bar gets one at the end of `right` unless
placed or `errors: false`. `.error` (singular) is the state class on a widget whose callback threw.

| Kind | Example | Clears |
| --- | --- | --- |
| `config` | Config failed at startup or on an edit | On the next config that loads |
| `css` | A CSS file failed to parse | When it parses |
| `validation` | A reactive value failed its check | By "Clear" |
| `exception` | A prop, derive, effect, handler, poll, timer, IPC handler or setup threw | By "Clear" |
| `rejection` | An unhandled promise rejected | By "Clear" |
| `stall` | The main loop stalled over 1 s | By "Clear" |

- A programming error is a `TypeError`, `ReferenceError`, `RangeError`, `SyntaxError`, a plain
  `Error` from config code, or API misuse. Host I/O errors, `HttpError` and `AbortError` are
  operational.
- Lunebar wraps everything it calls, so most errors carry their widget and `file:line`; floating
  promises are caught by the engine's rejection tracker.
- Entries deduplicate by kind, `file:line` and message (count and last time); at most 50. A
  successful reload drops runtime entries.
- The widget shows `alert` and the count; `.warning` while only stalls are listed; tooltip is the
  newest message.
- The dropdown lists entries newest first: message, `file:line:col`, kind, widget, count, time, a
  revealer with the stack, "Copy" per entry and "Clear" for runtime entries.
- `bar.errors` is the same list as a signal of frozen entries
  `{ kind, message, file, line, column, stack, widget, count, first, last }`, with `clear()`.
- An edit that fails to load sends one notification, replaced by later failures and withdrawn when
  a load succeeds. Runtime errors don't notify.

## Slow callbacks and the watchdog

Every callback entered from the main loop goes through one wrapper that records its site and start
time in an atomic, and its duration on return (always on; tens of nanoseconds).

| Threshold | Action |
| --- | --- |
| 16 ms | `debug` log |
| 50 ms | `warn`: `slow callback 84 ms in widgets/github.js:12 (on_click, github)` |
| 1 s | Watchdog logs while stuck (again at 5 s, 30 s); on return an `error` and a `stall` entry |
| 5 s in JS | Interrupted (`JsEngine::set_deadline`): an uncatchable error, reported as `exception` |

The watchdog thread wakes every 500 ms and touches no GTK or JS state. Time inside a host function
or GTK can't be interrupted, only named. GTK's own layout and drawing aren't wrapped
(`GDK_DEBUG=frames`). The wrapper also totals time per site for `msg stats`.

## Looking inside a running bar

All take `--json`.

| Command | Prints |
| --- | --- |
| `info`, `outputs`, `services` | See [ipc.md](ipc.md#commands) |
| `errors [clear]` | The error widget's entries with stacks |
| `stats` | RSS and PSS; live signals, effects, owners, mounts per bar; polls and timers with `file:line` and last duration; child processes; stalls and the ten busiest sites |
| `log <level> [<source>]` | Sets the level until exit, across reloads |
| `heap` | JS memory by kind per runtime, and the bridge's live handles by kind |
