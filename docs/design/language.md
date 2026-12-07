# Language: Rust core, JavaScript (QuickJS-ng) config

**Decision (#134):** the bar is written in **Rust** (gtk4-rs, gtk4-layer-shell), and configs, custom
widgets and custom services are written in **JavaScript, run by QuickJS-ng** through `rquickjs`.
Built-in services are Rust; built-in widgets are JavaScript, written against the same API as custom
ones. This replaces the first stack, Vala + GJS ([below](#the-first-stack-vala--gjs)).

## Why

- **The audience is the author.** Lunebar is built for one user first, so the deciding factors are
  how quickly they can build and fix it and how pleasant the config is to write. The author writes
  JavaScript daily, and the config stays JavaScript whatever the core is written in.
- **Memory.** An idle bar takes 35 MB PSS against 55 MB for the Vala + GJS bar, measured like for
  like in headless Sway (the Rust spike, #133). QuickJS-ng itself is about 2 MB; GTK is
  now the floor.
- **In-process reload.** A fresh runtime costs about 1.1 ms to build, load and tear down, and
  memory levels off over hundreds of rebuilds. So a config change rebuilds the runtime instead of
  restarting the process, and Rust-side services stay connected across it
  ([architecture.md](architecture.md#reload-and-errors)). GJS can't do this (below).
- **One binary, few runtime dependencies.** No `gjs`, `mozjs`, `libsoup` or `json-glib`: QuickJS-ng
  is compiled in from C source by `rquickjs` (MIT). The spike's binary is 1.8 MB. GTK4, GLib and
  gtk4-layer-shell stay dynamically linked, as they must.
- **The compiler checks the threading rules.** JS-visible state is `!Send` (`Rc`, GTK objects), and
  work handed to the thread pool must be `Send + 'static`, so "only the main thread touches what JS
  can see" ([architecture.md](architecture.md#threads-and-avoiding-deadlock)) is a type error to
  break, not a convention.
- **Fast enough for a bar.** QuickJS-ng has no JIT and loses on tight loops, but a bar's work is
  small: a signal update through an effect to `Label.set_text` takes 3.7 µs (GJS: 1.4 µs), a JS to
  Rust call 102–125 ns, a Home Assistant event 65 µs (`docs/research/js-engine-benchmarks.md`).

**Costs**, accepted:

- **Hand-written bindings.** No GObject introspection: every `w.*` primitive and `bar.*` utility is
  a Rust host function plus its JS wrapper. The bridge keeps each binding short
  ([architecture.md](architecture.md#the-bridge)).
- **No ts-for-gir.** TypeScript definitions come from the JS layer's JSDoc (`tsc`) and from the
  services' declared fields, not from a GIR (#95).
- **The generator rule stays.** QuickJS-ng's promise hooks don't fire around `await`
  continuations either, so code that waits more than once is still a generator
  ([api.md](api.md#reactivity)).
- **Re-entry.** A GTK signal emitted synchronously during a host call can't enter JS while the
  runtime is borrowed; the bridge queues it and runs it before the host call returns
  ([architecture.md](architecture.md#the-bridge)).
- **Slower cold Rust builds** than valac; CI caches `~/.cargo` and `target/`.

## What was compared

`docs/research/js-engine-benchmarks.md` has the engines (GJS, V8, JavaScriptCore, QuickJS-ng,
Boa), measured headless on one machine; `docs/research/notes.md` ("Runtime measurements") has the
earlier host-language comparison.

| Option | PSS | Engine | Verdict |
| --- | --- | --- | --- |
| **Rust + QuickJS-ng** | 35 MB idle bar; engine 1.9 MB | Interpreter: `fib(30)` 130 ms, host call 102 ns, 2.3 ms cold start | **Chosen** |
| Vala + GJS | 55 MB idle bar; engine 23.6 MB | JIT: `fib(30)` 10 ms, GTK call 1.4 µs | The first stack; replaced (below) |
| Rust + V8 | engine 24.3 MB | JIT, fastest host calls (33 ns) | 48 MB binary, prebuilt static library that distro packaging forbids |
| Rust + JavaScriptCore | engine 36.9 MB | JIT | Most memory of all; LGPL, so linked dynamically against WebKitGTK |
| Rust + Boa | engine 13.6 MB | Pure Rust | Slower than QuickJS-ng on every measure (31 µs a signal update), 13 MB binary |
| Vala/C + PyGObject | 41 MB one-clock bar | Python | Slower calls and a GIL to manage |
| Zig, C, C++ with an embedded engine | 25–33 MB one-clock bar | Bindings by hand | Bindings by hand without Rust's checks; Zig's C importer fails on GLib headers |

Also rejected: declarative-only configs such as TOML (they cap flexibility at what the core
anticipated), and a Java host (JVM weight). Iced and other non-GTK toolkits fail R1 and R2
([README.md](README.md#options-considered)).

## Swappable engine

QuickJS-ng is chosen for its size, not because nothing else could work, so switching engines (V8, a
newer QuickJS fork) touches one module:

- All engine-specific code (runtime, module loading, the job queue, value conversion, error
  reports, the interrupt handler) sits behind one Rust trait, `JsEngine`, in `src/engine/`. Nothing
  else imports `rquickjs`.
- Host functions are written once against that trait, taking and returning plain values only
  (integers, floats, strings, booleans, `null`, plain objects and arrays), never engine handles.
- The bridge holds no engine value but the one `dispatch` function; widgets, handlers and timers
  are `u32` handles.
- The JS layer uses standard ES2023 plus the host object: no engine-specific globals or
  extensions.
- The JS test suite runs through the trait, so a second engine is checked by running the same
  tests.

## Spikes behind the decision

The spikes were removed once the port landed (#137); their code is at
[`a95952e:spikes/`](https://github.com/ankurs47/lunebar/tree/a95952e/spikes).

- **Rust + QuickJS-ng** (#133): a layer-shell bar with a clock, the load
  average and a click counter on every output, on a handle bridge and a small owner tree. Results:
  35 vs 55 MB PSS; a signal reaching a label through an effect; re-entry handled by the queue;
  disposing an owner frees every handle on both sides; blocking work on a pool resolving a Promise;
  a generator task keeping its owner across waits; 1.1 ms per runtime rebuild with memory levelling
  off; promise hooks don't fire around `await`.
- **Engine benchmarks** (`docs/research/js-engine-benchmarks.md`): the five engines above on the
  same scripts, alien-signals included.

## The first stack: Vala + GJS

Lunebar was first built in Vala with GJS (through #132). What that taught, and why it was replaced:

- **GJS can't reload in process.** A fresh `GjsContext` can't import GTK a second time (GJS's GTK
  overrides register a GObject type, and types can't be unregistered), and re-importing the config
  in one context leaves anything the old generation created outside tracked APIs running. So a
  config change restarted the process ([`spikes/gjs/`](https://github.com/ankurs47/lunebar/tree/a95952e/spikes/gjs), removed in #137).
- **Weight.** GJS with mozjs is about 22 MB, often absent on minimal Hyprland and Niri systems.
- **A GJS bug at the boundary** (details in `docs/research/notes.md`): a JS-implemented interface
  function returning `double` reached C as garbage. The handle bridge has no JS-implemented
  interfaces, so the rule that came from it is gone.
- **Introspection was the main gain**: free bindings for every Vala class and ts-for-gir
  definitions. The port gives that up for the reasons above.
- **The owner can't cross `await`** in GJS 1.90 either (#90): the generator rule predates the port.

## Consequences

- **Built-in services are Rust** (D-Bus, compositor IPC and files through `gio` on GLib's main
  loop; audio through libpulse, #39). Some sources can't be reached from JS at all (the
  Wayland protocols of the generic backend, libpulse), which is one reason services aren't JS
  ([services.md](services.md#why-built-in-services-are-rust)).
- **Config code reaches the system only through Lunebar's API.** There is no `gi://`: GTK, GLib and
  Gio aren't visible to JS. Custom services use `bar.http`, `bar.dbus`, `bar.process` and the rest
  ([api.md](api.md)); widgets are built from `w.*`.
- **Reload is in process**, with the previous runtime kept on a bad config.
- **No script sandbox.** The config is the user's own code; the API is the only way out of the
  engine. Keeping the main loop responsive is a convention (async APIs only), backed by a watchdog,
  which can now interrupt runaway JS ([diagnostics.md](diagnostics.md#slow-callbacks-and-the-watchdog)).
- **Dependencies:** GTK4, gtk4-layer-shell, GLib; everything else compiled in.
- **Tooling:** cargo, rustfmt, clippy (warnings fail the build), rust-analyzer; Biome for JS.

## Open questions

Settled in #13 (config schema and JS API), unchanged by the port:

- Configs are JavaScript, with no TypeScript in v1; type checking comes from generated definitions
  written into the config folder by `lunebar init` ([config.md](config.md#javascript-not-typescript-editor-support)).
- The utility API's names and shapes ([api.md](api.md)).
- The widget API's JS form: `w.*` returns blueprints built per mount, and Rust services are wrapped
  as signals ([api.md](api.md#widget-syntax), [api.md](api.md#services-in-js)).
- Code that waits more than once is a generator (#90).

The JS linter and formatter is Biome (`biome.json`).
