# IPC and CLI

One executable is both the bar and its client. `lunebar` runs the bar; `lunebar msg ...` talks to
the running bar over a Unix socket, for compositor keybindings and scripts; `lunebar check` and
`lunebar init` work on config folders without a running bar. Settled in #17; the skeleton is #32.

**Built so far (#32):** running the bar with `--config`, `--replace` and `--log-level`; `check`;
the socket, the lock and signals; `msg call|reload|outputs|services|info|quit`; `bar.ipc.on`;
`msg open|close|toggle` (#75; the error for a hidden bar comes with `bar` in #52). The
rest comes with its feature: `init` (#59), `secret` (#94), `bar` (#52),
`errors|stats|log|heap` (#91), and `services --verbose`, which needs the owners' names from the
JS side.

## Commands

| Command | Does |
| --- | --- |
| `lunebar [--config <dir>] [--replace] [--log-level <spec>]` | Runs the bar in the foreground. `--config` defaults to `$XDG_CONFIG_HOME/lunebar`; `--replace` asks a running bar on the same display to quit first (below); `--log-level` overrides `log_level` (`debug`, or `info,network=debug`; [diagnostics.md](diagnostics.md#the-log)) |
| `lunebar check [<dir>]` | Loads a config in a child process without showing bars and prints errors as `file:line:col: message` ([config.md](config.md#validation-and-lunebar-check)) |
| `lunebar init [<dir>] [--types]` | Writes a starter config and editor support (#59, [config.md](config.md#javascript-not-typescript-editor-support)) |
| `lunebar secret set\|clear <name>` | Stores or removes a secret in the keyring for `bar.secret(name)` ([api.md](api.md#secrets)). `set` reads the value from stdin, never from the arguments, so it stays out of shell history; at a terminal it prompts without echo |
| `lunebar msg <command> ...` | Sends one command to the running bar. The table below |
| `lunebar --version`, `--help` | |

`lunebar --test <file.js>` is a hidden entry for the test suite: it boots the JS runtime from the
embedded resources without showing bars and runs one test module
([architecture.md](architecture.md#source-layout-and-internals)). `--help` doesn't list it.

`lunebar msg` commands:

| Command | Does | Prints |
| --- | --- | --- |
| `open\|close\|toggle <name> [--output <o>]` | A dropdown, by its widget's `name` (#75, [dropdowns.md](dropdowns.md#opening-from-outside-the-bar)). Default output: the focused one, falling back to the first bar | Nothing |
| `bar show\|hide\|toggle [<bar>] [--output <o>]` | Bar visibility (#52). Default: every bar on every output; a bar name and `--output` narrow it | Nothing |
| `call <name> [<arg>...]` | Runs the `bar.ipc.on(name, fn)` handler with the args as strings (below). With no name, lists the handlers | What the handler returns |
| `reload` | Reloads the config in a new runtime, as an edit would. A config that fails to load keeps the running one | The load's errors, if any |
| `outputs` | Each connected output's `connector`, `make`, `model`, `description`, and the bars on it with their visibility; the fields `output` matches on ([config.md](config.md#matching-outputs)) | A table |
| `services [--verbose]` | Started services, their feeds, running or lingering, and subscribers ([services.md](services.md)) | A table |
| `info` | Version, pid, uptime, config folder, socket, backend, `bar.caps`, log level, time to first frame | Key–value lines |
| `errors [clear]` | The caught errors `w.errors` lists, with stacks; `clear` clears the runtime ones ([diagnostics.md](diagnostics.md#the-error-widget)) | A list |
| `stats` | Memory, reactive-core counts, polls and timers, child processes, stalls and the busiest callback sites ([diagnostics.md](diagnostics.md#looking-inside-a-running-bar)) | Tables |
| `log <level> [<source>]` | Sets the log level until the bar exits ([diagnostics.md](diagnostics.md#the-log)) | Nothing |
| `heap` | The JS engine's memory by kind (objects, strings, functions, shapes, atoms) for each live runtime | A table |
| `quit` | Exits cleanly: `bar.persist` writes flush, children are killed | Nothing |

Words starting with `--` are options up to a lone `--`, after which every word is an argument
(`lunebar msg call my_cmd -- --flag`). A value follows its option after `=` or a space
(`--output=DP-1`, `--output DP-1`). `close` with no name closes whichever dropdown is open.
Every `msg` command takes `--json`, which prints the bar's reply as JSON instead of text, for
scripts. Exit status: 0 on success, 1 when the bar reports an error (an unknown name, a handler
that threw, a config that failed to load), 2 for a usage error, 3 when no bar is running. Errors
go to stderr. An unknown dropdown, bar or handler name lists the known ones:

```
$ lunebar msg toggle clok
lunebar: no dropdown named 'clok' (did you mean 'clock'?); dropdowns: clock, volume, network, ...
```

The client path initialises neither GTK nor the JS engine, so `lunebar msg` costs about a process start,
which matters for keybindings.

**Not in v1:** an event stream (`lunebar msg subscribe`); the bar consumes state, it doesn't
publish it, and a script wanting workspaces asks the compositor. A command that evaluates
JavaScript: `bar.ipc.on` covers what a keybinding needs and keeps the commands in the config. Shell
completions.

Keybindings, as the reference config would write them:

```lua
-- Hyprland
bind("Mod + N", exec("lunebar msg toggle notifications"))
bind("Mod + B", exec("lunebar msg bar toggle"))
```

```kdl
// Niri
Mod+N { spawn "lunebar" "msg" "toggle" "notifications"; }
Mod+B { spawn "lunebar" "msg" "bar" "toggle"; }
```

## Custom commands: `bar.ipc.on`

```js
const theme = bar.persist('theme', { palette: 'mocha', shape: 'leaf' });
bar.ipc.on('theme', (key, value) => theme.update(t => ({ ...t, [key]: value })));

const vpn = bar.state(false);
bar.ipc.on('vpn', async () => {
  await bar.exec(['nmcli', 'connection', vpn.peek() ? 'down' : 'up', 'work']);
  return vpn.peek() ? 'off' : 'on';
});
```

```
$ lunebar msg call theme palette nord
$ lunebar msg call vpn
on
```

- **Arguments are strings**, as typed; the handler parses numbers itself. Over the raw socket they
  may be any JSON values, which the handler receives as they are.
- **The return value is the reply.** A Promise is awaited, for up to 10 s (everything that waits
  has a timeout, [architecture.md](architecture.md)). A string prints as is, `undefined` prints
  nothing, anything else prints as JSON. A throw or rejection becomes the error, exit status 1.
- **One handler per name.** Registering a name that already has a live handler throws. A handler
  belongs to the owner it was registered in, like an event handler ([api.md](api.md#reactivity)):
  at the top level of a module it lives as long as the process, while one in a component would be
  registered once per mount and throw on the second bar, so handlers go at the top level.
- **Names** follow the config's naming: `snake_case`, letters, digits and `_`.
- The handler runs on the main thread like any callback; `bar.dropdown.toggle(name, { output })`
  and the services are there to call. Which output the user is on is
  `svc.compositor.focused_output`.

## Socket and protocol

**Decision: a Unix socket with JSON lines, not D-Bus.** GApplication would give single instance
and command forwarding over the session bus for free, but its unique name is per bus, and a nested
or headless compositor (`tools/bench/run.sh`, local backend tests) shares the session bus with the
real one, so a test bar would find the desktop's bar and hand its command line over. The bus name
would also drop for the length of every `--replace`. A socket is per Wayland display, and any
language can reach it (`socat`, `nc -U`, a Python script), as with
Hyprland's, Niri's and Sway's own sockets. The bar uses GApplication without uniqueness
(`NON_UNIQUE`).

- **Path:** `$XDG_RUNTIME_DIR/lunebar/<display>.sock`, where `<display>` is the base name of
  `$WAYLAND_DISPLAY` (`wayland-1`). The folder is mode 0700. `LUNEBAR_SOCKET` overrides the path for
  both the bar and the client. The bar sets `LUNEBAR_SOCKET` in its children's environment, so a
  script started by `bar.exec` or `bar.spawn` reaches the bar that started it.
- **Protocol:** one request per connection. The client writes one JSON object and a newline; the
  bar writes one JSON object and a newline and closes.

  ```json
  {"command": "toggle", "args": ["clock"], "options": {"output": "DP-1"}}
  {"ok": true, "result": null}
  {"ok": false, "error": "no dropdown named 'clok' (did you mean 'clock'?)"}
  ```

  `command` is the `msg` subcommand (`bar show` is `"bar.show"`), `args` the positional
  arguments, `options` the flags without their dashes. `result` is what `--json` prints. The
  client checks the command line (clap, a usage error exits 2); the bar answers an unknown
  command with an error and takes a raw request's arguments as they come.
- **Timeouts:** the client waits 5 s to connect and 15 s for a reply (a `call` handler has 10);
  the bar drops a connection that sends nothing complete within 1 s. Requests are handled on the
  main loop with GIO's async socket APIs, never blocking it.
- **Who may connect:** the socket's permissions, so the user's own processes only. There is no
  further authentication; nothing reachable over the socket goes beyond what the user's config
  already does.

## Single instance and restarts

**One bar per Wayland display.** At start the bar takes an exclusive `flock` on
`<display>.lock` next to the socket. If the lock is held, a bar is running: `lunebar` prints its pid
and exits with status 1, or with `--replace` sends it `quit`, waits up to 5 s for the lock and
starts. Holding the lock, it removes a stale socket file left by a crash and binds a new one. The
lock, not a connect attempt, decides, so two bars started at once can't both win.

**Reloads stay in the process.** A config edit, `reload` or `SIGHUP` rebuilds the JS runtime and
keeps the process, its pid, the socket, the lock, the Wayland connection and the services
([architecture.md](architecture.md#reload-and-errors)). Requests that arrive during a reload are
answered on the main loop once it finishes, well inside the client's timeout.

**State that crosses a reload.** Everything on the Rust side: `bar.persist` values, the manual
visibility from `lunebar msg bar hide` (a bar hidden from a keybinding stays hidden through a
config edit), bar windows whose options didn't change, and the services' connections. JS state
and the open dropdown do not survive. A new process (`--replace`, a login) starts with
`bar.persist` values from `$XDG_STATE_HOME` and every bar shown.

**Signals.** `SIGTERM` and `SIGINT` quit cleanly, like `msg quit`. `SIGHUP` reloads, like
`msg reload`, so a systemd unit can use `ExecReload=kill -HUP $MAINPID`. No `SIGUSR1` toggles:
signals carry no arguments or replies, and `lunebar msg` does it.

**Running it.** `lunebar` logs to stderr, or the journal when started by systemd
([diagnostics.md](diagnostics.md#the-log)), and stays in the foreground. A packaged user unit, `lunebar.service`, is `PartOf=graphical-session.target`, like the
reference's `quickshell.service`; compositors that don't use the systemd graphical session start
`lunebar` from their own config.

## Visibility

`lunebar msg bar hide` unmaps the bar's layer surface, so its exclusive zone goes too and windows
take the space; `show` maps it again. A manually hidden bar stays hidden while a fullscreen window
comes and goes; `hide_on_fullscreen` ([config.md](config.md#bars)) hides the bar on top of that,
so a bar shows only when neither hides it. An open dropdown on a bar that hides closes, and opening
one on a hidden bar is an error. Config code
has no visibility API in v1: hiding is the user's, from a keybinding.
