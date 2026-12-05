# Errors, logging and diagnostics

How Lunebar reports what goes wrong: the log, the error widget on the bar, slow-callback warnings,
and the `lunebar msg` commands for looking inside a running bar. Settled in #18. What happens on a
broken config (fallback at startup, keeping the running bar on a bad edit) is in
[architecture.md](architecture.md) ("Reload and errors"); the watchdog's place in keeping the main loop
responsive is in the same file.

The split: **programming errors are shown, operational failures are logged.** An exception from
config code, a config that fails its check or CSS that doesn't parse goes to the error widget,
because the user has something to fix. A daemon that went away, a request that timed out or a
network that's down is logged and reaches widgets as data (`available`, a poll's `.error`), because
it fixes itself.

## The log

**Destinations.** One stream: stderr. When stderr is the journal (`JOURNAL_STREAM` matches it, as
under `lunebar.service`), Lunebar writes structured entries to journald instead, so
`journalctl --user -u lunebar` filters by level and field. Lunebar installs its own GLib log writer
(`g_log_set_writer_func`), so GTK's and GLib's messages go the same way as Lunebar's and obey the
same level. No log file: the journal or the terminal already keeps it, and a file needs rotating.

On a terminal a line is short, with the time only when stderr isn't the journal:

```
10:42:07.381 W config  widgets/github.js:12: rate limited, retrying in 60 s
10:42:09.004 W network NetworkManager: GDBus.Error:...ServiceUnknown (logged once)
```

Journal entries carry `PRIORITY`, `MESSAGE`, `CODE_FILE`, `CODE_LINE`, `CODE_FUNC`, `GLIB_DOMAIN`
and Lunebar's own `LUNEBAR_SOURCE` (below) and `LUNEBAR_WIDGET` (the widget's `name`, when there is
one).

**Levels.** `debug`, `info`, `warn`, `error`, mapped to GLib's `DEBUG`, `INFO`, `WARNING` and
`CRITICAL`. The default is `info`. Libraries' messages map the same way (GLib's `MESSAGE`
counts as `info`), but their `info` and `debug` show only for the domains `G_MESSAGES_DEBUG`
names, as under GLib's own writer, so GTK's start-up chatter (its Vulkan loader messages) stays
out of the log.

| Level | Used for |
| --- | --- |
| `error` | Programming errors (each also goes to the error widget, below); a config that fails its check |
| `warn` | Operational failures, logged once per streak (a service going away, a poll failing) and again on recovery; slow callbacks; library warnings |
| `info` | Startup and reload (config folder, backend, outputs, time to first frame), bars mapped and unmapped, services starting and stopping |
| `debug` | Feeds starting and stopping, every IPC request, D-Bus and HTTP calls, callbacks over one frame (16 ms) |

**Choosing the level.** Most specific wins:

1. `lunebar msg log <level> [<source>]`: changes it in the running bar until it exits, across
   reloads, for turning on debug without an edit (which would reload and lose the state being
   looked at).
2. `lunebar --log-level <spec>`: for the process.
3. `log_level` in the config ([config.md](config.md#top-level-keys)).

A level is one word (`'debug'`) or per source:
`{ '*': 'info', network: 'debug', weather: 'debug' }`; the flag takes `info,network=debug`. A source
is `core`, `config` (code outside any service), the backend (`hyprland`, `niri`, `sway`,
`generic`), or a service's name, built-in or custom. `G_MESSAGES_DEBUG` still turns on info and
debug for library domains (`G_MESSAGES_DEBUG=Gtk`), since it's what those libraries' docs say; it
doesn't change Lunebar's own sources.

**Repeats are collapsed.** A callback that throws on every frame would fill the journal. Each
message site (`file:line` and the message) logs its first five occurrences in 10 s, then holds the
rest and logs `repeated 340 times in the last 10 s` when the burst ends. The error widget counts
instead (below).

**Logging from JS.** Config code and custom services use `console.log/info/warn/error/debug`; no
other logging API. QuickJS-ng has no `console`; Lunebar installs one with the usual formatting
(`%s`, `%o`, objects printed) that adds:

- `file:line` from the calling frame, relative to the config folder (`widgets/github.js:12`), or
  `lunebar:/` names shortened to `builtin/clock.js` for built-ins.
- The source from the current owner ([api.md](api.md#reactivity)): code running in a
  `bar.service('weather', ...)` setup, its feeds, families and effects logs as `weather`; other
  config code as `config`. So `log_level: { weather: 'debug' }` shows one service's
  `console.debug` without the rest, with no logger object to pass around.
- The widget's `name`, when the owner belongs to a mount.

`console.log` is `info`. `console.trace` logs the stack at `debug`; `console.time`/`timeEnd` log
the elapsed time at `debug`. `console.error` logs only; it does not add to the error widget, which
is for errors Lunebar catches, so a config doesn't fill it with things it already handles.

**In Rust.** Built-in services and the core log through GLib's structured logging with the source
as the domain (`Lunebar-network`, `Lunebar-core`; any other domain is a library). One module,
`src/log/`, is what both Rust and the JS `console` call, so both reach the same writer and filter.

- Rust logs with the `log` crate's macros. A service or backend passes its name as the target,
  `log::warn!(target: "network", "gone")`; any other code logs as `core` (a target that is a
  module path, `lunebar::...`, counts as `core`). The macros format only when the level is shown,
  and `log` records the call site's `file:line`; `log::log_enabled!` guards costly arguments. An
  operational failure is logged at `warn` with the error at the end of the message
  (`"can't connect: {e}"`). Lunebar's code doesn't use `eprintln!` or GLib's `g_warning!`.
- One `log::Log` implementation in `src/log/` sends the macros' records to GLib's structured log,
  so they reach the writer that GTK's messages reach.
- The JS `console` (`js/lunebar/console.js`) reaches the log through the `log` host function
  with the level, source, widget, `file:line` and message, since only JS knows the widget and the
  calling frame. The host function isn't documented or typed for config code; `console` is the
  API.
- Tests check what was logged through `log::capture()`, which records the thread's messages in
  place of the writer while it lives.

## The error widget

**`w.errors`** is a built-in widget ([builtins.md](builtins.md#werrors)) showing errors Lunebar
caught, with a dropdown listing them. It builds nothing while there are none. Each bar gets one at
the outer end of its `right` section unless the config places `w.errors()` in that bar itself;
the bar key `errors: false` leaves it off a bar (a second monitor). Its class is `.errors`, like
any built-in's type class; `.error` is the different state class on a widget whose callback threw
([theming.md](theming.md)).

**What goes in it**, as entries:

| Kind | Example | Clears |
| --- | --- | --- |
| `config` | The config failed at startup and the default is running; an edit failed its check | On the next config that passes |
| `css` | A CSS file failed to parse and the old provider is kept | When the file next parses |
| `validation` | A runtime value failed its check (a signal gave `position: 'middle'`) | When cleared |
| `exception` | A widget property, derive, effect, event handler, poll, timer, IPC handler or service setup threw or rejected with a programming error | When cleared |
| `rejection` | A promise nobody handled rejected with a programming error | When cleared |
| `stall` | The main loop stalled over 1 s in a callback (below) | When cleared |

A programming error is a JS `Error` other than an operational one: `TypeError`, `ReferenceError`,
`RangeError`, `SyntaxError`, a plain `Error` thrown by config code, and errors Lunebar raises for
API misuse (writing to a signal in a derive, an unknown option). Operational errors are an I/O or
D-Bus failure from a host function, `bar.http`'s HTTP and timeout errors, and `AbortError`; those are
logged at `warn` and reach the poll's or service's `.error`, not the widget. A config can still
throw an operational error on purpose and see it logged.

Lunebar knows the site of everything it calls (it wraps effects, handlers, polls and timers, and
awaits what they return), so most rejections are caught there with their widget and `file:line`.
A floating promise in user code is reported by the engine's promise rejection tracker, which adds
it as a `rejection` with the reason's stack.

**Entries are deduplicated** by kind, `file:line` and message: a repeat bumps a count and the last
time. At most 50 entries are kept; past that the oldest runtime entries go and the dropdown says how
many were dropped. A reload that loads drops the runtime entries, which belong to the old
runtime's code; `config` and `css` entries follow their own rules above.

**The widget** shows `bar.icon.alert` and, with more than one entry, the count; `.warning` while
only `stall` entries are present, otherwise none (so CSS colours it with `--danger` by default).
Its tooltip is the newest message.

**The dropdown** lists entries newest first. Each shows the message, `file:line:col`, the kind and
widget `name` if any, the count and when it last happened, and a revealer with the stack. Buttons:
"Copy" (the entry with its stack, to the clipboard, for an issue or a chat) per entry, and "Clear"
for all runtime entries. `config` and `css` entries have no clear button: they go when the cause is
fixed. Click-only, as every v1 dropdown ([dropdowns.md](dropdowns.md)). Opening a file in an editor
at a line is later: there's no portable way to ask for a line.

**`bar.errors`** is the same list for config code, a signal of an array of frozen entries
`{ kind, message, file, line, column, stack, widget, count, first, last }` (times in seconds since
the epoch), with `bar.errors.clear()`. `w.errors` is written against it, so a custom indicator is
possible.

**Desktop notifications.** An edit that fails its check sends one notification
(org.freedesktop.Notifications, if something owns the name) with the first error, since the user
is looking at their editor, not the bar. Later failures replace it (`replaces_id`), and it is
withdrawn when a check passes. Runtime errors don't notify: the widget is enough, and a loop that
throws would spam. The top-level `notify_errors: false` turns it off; the running config's value
applies, since the new one didn't load.

## Slow callbacks and the watchdog

Every callback Lunebar enters from the main loop (JS properties, derives, effects, event handlers,
polls, timers, IPC handlers, service updates, and Rust handlers of daemon events) goes through one
wrapper that records the site and the entry time in an atomic, and the time spent when it returns.
Reading the monotonic clock twice costs tens of nanoseconds, so it's always on.

| Threshold | Action |
| --- | --- |
| Over 16 ms (one frame) | `debug` log with the site and duration |
| Over 50 ms (about three frames, a visible hitch) | `warn` log: `slow callback 84 ms in widgets/github.js:12 (on_click, github)`, collapsed like any repeat |
| Over 1 s | The watchdog logs at `warn` while it's still stuck; when it returns, an `error` log with the total and a `stall` entry in the error widget |
| Over 5 s in JS | The engine interrupts the call: an uncatchable error ends it, reported as an `exception` at its site |

**The watchdog** is one thread that wakes every 500 ms and reads the atomic: if a callback has been
running over 1 s it logs `main loop stalled 1.2 s in widgets/github.js:12 (on_click)`, once, then
again at 5 s and 30 s. It touches no GTK or JS state (GLib's logging is thread-safe), so it works
while the main thread is stuck. It wakes twice a second rather than per callback, which keeps the
idle cost (R9) to a sleeping thread's wakeups; a stall is noticed between 1 and 1.5 s.

**Interrupting JS.** Each entry into JS sets a deadline 5 s ahead (`JsEngine::set_deadline`), and
QuickJS's interrupt handler, which the engine polls while running JS, ends the call once it passes:
`while (true) {}` costs one failed callback instead of the bar. Time spent inside a host function
or GTK can't be interrupted, which the async-only rule keeps short; the watchdog still names it.

It only sees stalls inside wrapped callbacks. GTK's own layout and drawing aren't wrapped; a slow
frame there shows as GTK's frame-clock warnings at `debug` (`GDK_DEBUG=frames`).

Thresholds are fixed in v1. They're set by what people see (a frame, a hitch, a freeze), not by the
machine, and a config that is slow on purpose is exactly what they should catch.

**Per-site totals.** The wrapper also adds each call's time to its site's total and count. `lunebar
msg stats` lists the top sites, which answers "what is using CPU while the bar is idle" (R9)
without a profiler.

## Looking inside a running bar

The issue's `lunebar msg debug` is split into commands that each answer one question, next to the
ones [ipc.md](ipc.md) already has. All take `--json`.

| Command | Prints |
| --- | --- |
| `info` (existing) | Version, pid, uptime, config folder, socket, backend, `bar.caps`, log level, time from start to the first frame |
| `outputs` (existing) | Each output's fields and its bars |
| `services` (existing) | Services, their feeds, running or lingering, and subscribers |
| `errors [clear]` | The error widget's entries, as the dropdown shows them with stacks; `clear` clears the runtime ones |
| `stats` | Memory: RSS and PSS (from `/proc/self/smaps_rollup`). Reactive core: live signals, effects, owners and mounts per bar. Polls and timers: each with `file:line`, interval, whether it runs, last duration and failures. Child processes with pids and commands. Main loop: stalls, slow callbacks, and the ten sites with the most total time |
| `log <level> [<source>]` | Sets the log level until the next restart (above) |
| `heap` | The JS engine's memory by kind (objects, strings, functions, shapes, atoms; count and bytes) for each live runtime (`JsEngine::memory`), and the bridge's live handles by kind, for chasing leaks |

`stats` counts what Lunebar tracks itself. Counting every GObject needs debug builds of GLib, so it
doesn't; `heap` covers the JS side.

## Decided here

- **Programming errors are shown, operational failures are logged**; I/O, D-Bus, HTTP and
  timeout errors are operational.
- **Log to stderr, or journald when stderr is the journal**, through one GLib writer for Lunebar
  and its libraries. No log file.
- **Levels** `debug`/`info`/`warn`/`error`, default `info`, per source; `msg log` > `--log-level` >
  `log_level`. `G_MESSAGES_DEBUG` still works for library domains. Repeats collapse after five in
  10 s.
- **No logging API besides `console`.** Lunebar's `console` adds `file:line`, the source (from the
  owner: a custom service's name, or `config`) and the widget. One internal host function,
  undocumented for config code.
- **The error widget is a built-in, `w.errors`** (renaming the `.lunebar-error` placeholder to fit
  the snake_case and type-class conventions), added to each bar unless placed or `errors: false`.
  Kinds `config`, `css`, `validation`, `exception`, `rejection`, `stall`; deduplicated, at most 50;
  config and CSS entries clear when fixed, the rest by "Clear". `bar.errors` exposes the list.
- **A failed edit sends one desktop notification**, replaced and withdrawn as checks change;
  `notify_errors: false` turns it off.
- **Slow callbacks:** 16 ms debug, 50 ms warn, 1 s stall (watchdog, error widget), 5 s in JS
  interrupted, fixed. The watchdog wakes every 500 ms.
- **No `msg debug`:** `info` gains uptime, log level and startup time; new `errors`, `stats`, `log`
  and `heap`.
