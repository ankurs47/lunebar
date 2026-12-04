# Language: Vala core, JavaScript (GJS) config

**Decision:** the bar is written in **Vala**, and configs, custom widgets and custom services are
written in **JavaScript, run by GJS** (GNOME's SpiderMonkey-based runtime). Built-in services are
Vala; built-in widgets are JavaScript, written against the same API as custom ones.

## Why

- **The audience is the author.** Lunebar is built for one user first, so the deciding factors are
  how quickly they can build and fix it and how pleasant the config is to write. The author writes
  JavaScript daily (alongside Java, Python, Go and C++).
- **GTK's own stack.** Vala is GNOME's language: GTK4, GIO, libsoup and gtk4-layer-shell ship Vala
  bindings, D-Bus interfaces become typed proxies from a declaration, and everything is async with
  `yield` on GTK's main loop. One event loop, no channels between threads.
- **Free bindings.** Vala generates GObject introspection data for Lunebar's own API, so GJS sees
  every service and widget class with no hand-written binding layer. The same data feeds
  TypeScript definitions (ts-for-gir), so config authors can get completion and type checking.
- **Fast enough by a wide margin.** GJS's JIT makes it the fastest script engine measured, and the
  whole bar fits easily in R9's 60–150 MB (below).
- **One executable.** Built-in JS, default CSS, the default config and the API's introspection
  data are embedded as GResources, so a release is one binary plus system libraries.

## What was compared

All on one machine; GTK figures in headless Sway (20–25% low on memory compared with a live
session). Details: `docs/research/notes.md`, "Runtime measurements".

| Option | One-clock bar PSS | Script engine | Verdict |
| --- | --- | --- | --- |
| **Vala + GJS** | 25 MB (Vala) / 45 MB (GJS bar) | Fastest measured (`fib(30)` 10 ms); GTK calls 1.4 µs from JS | **Chosen** |
| Vala/C + PyGObject | 41 MB | Python: quick on dict and JSON work, 10× slower than GJS on logic; GTK calls 1.6 µs | Free bindings too, but slower calls and a GIL to manage |
| C, C++ with an embedded engine | 25 MB (33 MB with gtkmm) | Depends on the engine; bindings by hand | More binding work, no safety gain |
| Zig with an embedded engine | 28 MB | Bindings by hand | Zig 0.16's C importer fails on GLib headers; pre-1.0 churn |
| Go + goja | not measured | goja 45× slower than GJS on `fib(30)` | Pure-Go engines are slow; real ones need cgo |

Also rejected: V8 (weight and build complexity), declarative-only configs such as TOML (they cap
flexibility at what the core anticipated), and a Java host (JVM weight).

## Spikes behind the decision

All in `spikes/gjs/`.

- **Embedding GJS, and reload.** A fresh `GjsContext` per reload doesn't work: GJS's GTK overrides
  register a GObject type, and types can't be unregistered, so a second context can't import GTK.
  One long-lived context that re-imports the config as a new ES module works (about 6 ms per
  reload; memory levels off near 150 MB RSS), but anything the old generation created outside
  tracked APIs keeps running. **Decision: the bar restarts its process when the config changes.**
  Once settled the config rarely changes, and a restart guarantees clean state.
- **One executable** (`embed/`). JS modules, CSS and the API's typelib are compiled in as
  GResources; the binary loads its typelib into GJS's repository from its own resources at
  startup, and GJS imports `resource:///` modules, relative imports included. Run from an empty
  directory with no typelib path set: works.
- **Service shape** (`service-shape/`). A Vala service used from GJS: `async` methods are awaitable
  (errors become exceptions), `Gio.ListStore` models notify adds and per-item property changes,
  properties notify individually.
- **A GJS bug** (`double-return-bug/`). A JS-implemented interface or virtual function returning
  `float`/`double` reaches C as garbage: `set_ffi_arg()` in `gi/function.cpp` stores floating-point
  results through an integer `ffi_arg`, unchanged since at least 1.66. Out-parameters and property
  reads by name work. **Rule: Vala code reads JS-provided objects through properties and `notify`,
  never interface getters; Lunebar interfaces never return `double`.** An upstream issue is drafted.
- **Vala's service stack** (`spikes/language-choice/vala-http-dbus/`). libsoup: about 170 µs of
  client overhead per keep-alive request. D-Bus: 0.14 ms round trips, 0.1 µs cached property reads.
  json-glib is slow (32 µs for a 1 KB event) but irrelevant at bar rates; yyjson (0.6 µs) is the
  fast option through a small binding.

## Consequences

- **Built-in services are Vala** (D-Bus via GIO, HTTP/WebSocket via libsoup, compositor IPC over
  GIO sockets, audio via WirePlumber or libpulse). Some sources have no introspection data (the
  Wayland protocols of the generic backend, libpulse), which is one reason services aren't JS.
- **Custom services are friendly JavaScript.** Users never touch libsoup, GIO, JSON parsers or
  GObject: Vala utility classes wrap the libraries, and a thin JS layer embedded in the binary turns
  them into the `bar.*` API. A custom service is a plain JS object of reactive signals made with
  `bar.service`, and Vala services are wrapped into the same shape. A Home Assistant WebSocket
  service written straight against libsoup (`spikes/gjs/ha-js/`) proves the plumbing; details in
  [services.md](services.md).
- **Reload is a process restart.** Owner-style cleanup is still needed for dropdowns, whose content
  is built on open and disposed on close.
- **No script sandbox.** The config is the user's own code with full access to GObject
  introspection; there is no instruction budget. Keeping the main loop responsive is a convention
  (async APIs only), backed by a watchdog.
- **Dependencies:** GTK4, gtk4-layer-shell, libsoup 3, GJS (with mozjs, about 22 MB; present on
  GNOME desktops, often absent on minimal Hyprland/Niri systems, so packages declare it).
- **Tooling:** Meson, valac, vala-language-server, and a JS/TS linter and formatter.

## Open questions

Settled in #13 (config schema and JS API):

- Configs are JavaScript, with no TypeScript in v1; type checking comes from generated definitions
  (ts-for-gir for the Vala side, `tsc` declarations for the JS layer), written into the config
  folder by `lunebar init` ([config.md](config.md#javascript-not-typescript-editor-support)).
- The utility API's names and shapes ([api.md](api.md)).
- The widget API's JS form: `w.*` returns blueprints built per mount, and Vala services are wrapped
  as signals ([api.md](api.md#widget-syntax), [api.md](api.md#services-in-js)).

- Code that waits more than once is a generator (#90): GJS can't keep an owner across `await`, so
  callbacks `yield` and Lunebar resumes them with the owner set ([api.md](api.md#reactivity)).

The JS linter and formatter is Biome (`biome.json`).
