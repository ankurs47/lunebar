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
- **Every wait on the socket is bounded.** The bar reads a request for 1 s, caps it at 64 KiB
  (the chunk holding the newline may carry it a little past), answers within 10 s (a handler
  that never settles gets an error), and gives up writing the reply after 5 s. The client waits
  5 s to write and 15 s for the reply; `--replace` hands its quit request what is left of its
  5 s, so the whole wait ends at the deadline. A socket whose permissions can't be set to 0600
  is removed, not left open.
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
| `bar show\|hide\|toggle [<bar>] [--output <o>]` | Bar visibility |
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

## Custom commands and the rest

Commands, `msg` and custom handlers are the docs site's reference:
[docs/ipc.html](../ipc.html). The internals worth keeping here:

- A request during a reload goes to the runtime that results; the socket, lock and Wayland
  connection survive a reload, only the JS runtime is rebuilt.
- The inspection commands (`errors`, `stats`, `log`, `heap`, `persist`) are planned.

## Visibility

- **Hide unmaps the layer surface,** so the exclusive zone goes too; a window is made unmapped and
  mapped once nothing hides it, so a hidden bar never flashes at a reload or hotplug.
- **Manual hide and `hide_on_fullscreen` are independent;** a bar shows only when neither hides
  it. The app holds both, not the runtime: manual hides by placement key (`main@DP-1`), kept
  through reloads and unplugging, not across processes.
- **`toggle` hides the chosen bars if any shows,** else shows them, so one key flips them together.
- **Fullscreen is per output,** from the compositor's lists: a fullscreen window on an active
  workspace, or the focused one where windows don't name their workspace (generic). Hyprland's
  maximized flag doesn't count. The app follows the compositor service's snapshots after the
  runtimes do.
- **The runtime hears which bars are hidden** (a `hidden` bars event, sent when the set changes):
  the open dropdown on one closes, and opening one there is an error; with no output given, a
  shown bar's copy is chosen first.
- No config-side visibility API in v1.
- **Compositor defaults,** checked on Sway 1.12 and Niri 26.04 (nested) in headless Sway: a
  fullscreen window covers a `top` bar, its zone still reserved; an `overlay` bar stays on top.
  Hyprland not checked: it doesn't run nested in headless Sway.
