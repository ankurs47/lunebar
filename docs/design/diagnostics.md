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

## The error widget and the rest

The error widget, stall handling and the inspection commands are planned (the site marks them
TODO); the log and `console` are the site's reference: [docs/diagnostics.html](../diagnostics.html).
