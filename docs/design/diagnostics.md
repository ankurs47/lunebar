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
- **A failed edit sends one desktop notification** (`notify_errors: false` turns it off), from
  Rust, while the config or a stylesheet fails; withdrawn once none does
  ([below](#failed-edit-notification)).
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

QuickJS-ng has no `console`; Lunebar's (`js/lunebar/core/console.js`) formats as usual (`%s`, `%o`) and
adds `file:line` relative to the config folder, the source from the current owner (a
`bar.service('weather')` logs as `weather`, other config code as `config`), and the widget's
`name`. `console.log` is `info`; `trace`, `time`/`timeEnd` log at `debug`. `console.error` doesn't
add to the error widget. It reaches Rust through an undocumented `log` host function.

### From Rust

`log::warn!(target: "network", "can't connect: {e}")`; module-path targets count as `core`. One
`log::Log` in `src/platform/log/` forwards to GLib's structured log. Tests check output with
`log::capture()`.

## Failed-edit notification

A typo in `init.js` or `style.css` keeps the previous bar (or styles) running, which looks like
nothing happened; one desktop notification says why.

- **Rust, not `svc.notifications`.** It must work when `init.js` doesn't load and without any JS
  service: `app/edit_errors.rs` keeps the state, `platform/dbus/notifier.rs` talks to
  `org.freedesktop.Notifications` on the session bus. `EditErrors` takes the `Notifier` trait
  (`App::new` gives it `DesktopNotifier::session()`); tests use
  `testing::notifications::FakeNotifier`.
- **D-Bus:** async `GetCapabilities`, `Notify` and `CloseNotification` with the usual timeout
  (connecting to the bus too) and `NO_AUTO_START` (a bar starts no daemon). No daemon is a logged
  warning, nothing more. The body is plain text, escaped for a daemon announcing `body-markup`
  (mako, dunst, swaync), so `<anonymous>` or `&&` in an error shows as written.
- **Which parts fail** are tracked apart: the config (a reload rejected, or at startup the user's
  `init.js` failing so the default runs) and the styles (any stylesheet's last parse had
  errors). The notification names every failing part's error, cut to six lines each; the log has
  them all.
- **One notification:** the first failure shows it; later changes replace it (`replaces_id`), and
  it's withdrawn only once no part fails. A clean `init.js` reload doesn't withdraw it while
  `style.css` is still broken. A change while `Notify` hasn't answered waits for its id, so it
  replaces rather than doubles.
- **Which `notify_errors` applies:** the running config's, set when it loads, together with the
  config's own outcome and before its styles apply, so a config turning it off (or fixing itself
  while turning it on) never flashes one. Failures before any config has run (the styles load
  first at startup) wait for the first config's value; if no config runs at all, it's on. The
  default config leaves it on. Turning it off withdraws what shows.

## The error widget and the rest

The error widget, stall handling and the inspection commands are planned (the site marks them
TODO); the log and `console` are the site's reference: [docs/diagnostics.html](../diagnostics.html).
