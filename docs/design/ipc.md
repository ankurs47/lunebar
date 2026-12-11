# IPC and CLI

One executable is both the bar and its client.

## Decisions

- **A Unix socket with JSON lines, not D-Bus.** GApplication's unique name is per session bus,
  which nested and headless test compositors share with the desktop; a socket is per Wayland
  display and reachable from any language. GApplication runs `NON_UNIQUE`.
- **One bar per Wayland display,** decided by an exclusive `flock`, not a connect attempt.
- **Reloads stay in the process;** only `--replace` restarts it.
- **Custom commands are `bar.ipc.on` handlers;** no command evaluates JS.
- **No event stream** (`msg subscribe`) and no `SIGUSR1` toggles.
- The client initialises neither GTK nor the engine, so `lunebar msg` costs a process start.

## Commands

| Command | Does |
| --- | --- |
| `lunebar [--config <dir>] [--replace] [--log-level <spec>]` | Runs the bar in the foreground. `--config` defaults to `$XDG_CONFIG_HOME/lunebar` |
| `lunebar check [<dir>]` | Loads a config without bars and prints `file:line:col: message` |
| `lunebar init [<dir>] [--types]` | Starter config and editor support, keeping files that exist; `--types` rewrites only `types/` |
| `lunebar secret set\|clear <name>` | Keyring secret for `bar.secret`; `set` reads stdin. A running bar then gets `reload`; one that fails to reload is reported, and the command still succeeds |
| `lunebar msg <command> ...` | One command to the running bar (below) |

`lunebar --test <file.js>` is a hidden entry for the JS test suite.

| `lunebar msg` | Does |
| --- | --- |
| `open\|close\|toggle <name> [--output <o>]` | A dropdown by its widget's `name` |
| `bar show\|hide\|toggle [<bar>] [--output <o>]` | Bar visibility (#52) |
| `call <name> [<arg>...]` | Runs a `bar.ipc.on` handler and prints its reply; no name lists handlers |
| `reload` | Reloads the config; prints load errors |
| `outputs` | Each output's match fields and its bars |
| `services [--verbose]` | Started services, feeds and subscribers |
| `info` | Version, pid, uptime, config, socket, backend, caps, log level, time to first frame |
| `errors [clear]`, `stats`, `log <level> [<source>]`, `heap` | See [diagnostics.md](diagnostics.md#looking-inside-a-running-bar) |
| `persist [clear [<key>]]` | `bar.persist` keys and values |
| `quit` | Exit cleanly |

Every `msg` command takes `--json`. Exit status: 0 ok, 1 the bar reported an error, 2 usage error,
3 no bar running. An unknown name lists the known ones with a suggestion. Options run up to a lone
`--`.

```kdl
// Niri
Mod+N { spawn "lunebar" "msg" "toggle" "notifications"; }
```

## Custom commands

```js
const vpn = bar.state(false);
bar.ipc.on('vpn', async () => {
    await bar.exec(['nmcli', 'connection', vpn.peek() ? 'down' : 'up', 'work']);
    return vpn.peek() ? 'off' : 'on';
});
// $ lunebar msg call vpn
```

- Arguments arrive as strings (any JSON over the raw socket).
- The return value is the reply, awaited up to 10 s: strings print as is, `undefined` prints
  nothing, anything else as JSON. A throw is exit status 1.
- One live handler per name; register at a module's top level (a component would register per bar
  and throw). Names are `snake_case`.

## Socket and protocol

- **Path:** `$XDG_RUNTIME_DIR/lunebar/<display>.sock` (`<display>` from `$WAYLAND_DISPLAY`), folder
  mode 0700; `LUNEBAR_SOCKET` overrides it and is set for the bar's children.
- **Protocol:** one request per connection; one JSON line each way.

  ```json
  {"command": "toggle", "args": ["clock"], "options": {"output": "DP-1"}}
  {"ok": true, "result": null}
  ```

  `bar show` is `"bar.show"`; `result` is what `--json` prints.
- **Timeouts:** client 5 s to connect, 15 s for a reply; the bar drops a connection that sends
  nothing complete within 1 s. Handled with GIO's async socket APIs on the main loop.
- **Access:** socket permissions only; nothing reachable goes beyond what the config already does.

## Single instance and restarts

- At start the bar takes `flock` on `<display>.lock`. If held, `lunebar` prints the running pid and
  exits 1, or with `--replace` sends `quit`, waits up to 5 s and starts. Holding the lock, it
  removes a stale socket and binds.
- A config edit, `reload` or `SIGHUP` rebuilds the JS runtime and keeps the process, socket, lock,
  Wayland connection and services. `bar.persist` values, manual bar visibility and unchanged bar
  windows cross a reload; JS state and the open dropdown don't.
- `SIGTERM`/`SIGINT` quit; `SIGHUP` reloads (`ExecReload=kill -HUP $MAINPID`).
- A packaged user unit `lunebar.service` is `PartOf=graphical-session.target`.

## Visibility

`msg bar hide` unmaps the layer surface, exclusive zone included. Manual hiding and
`hide_on_fullscreen` combine: a bar shows only when neither hides it. A dropdown on a bar that hides
closes. Config code has no visibility API in v1.
