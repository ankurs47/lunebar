# Embedded JavaScript Engines & Reactivity Evaluation

Evaluation of fine-grained reactivity libraries, five JavaScript runtimes (**GJS / SpiderMonkey**,
**V8**, **JavaScriptCore**, **QuickJS-ng**, and **Boa**), licensing, static linking, threading, and
the **Vala + GJS** vs **Rust + QuickJS-ng** architecture tradeoff for a scriptable Wayland status
bar.

## Reactivity Pattern & Libraries

Fine-grained reactivity (build-once mutable GTK4 widgets + signal effects + scoped owner disposal)
matches GTK4's retained-mode object model and localized bar updates (clock, volume, workspaces,
MPRIS).

| Library | Size (min+gz) | Deps | Scopes / Owners | License | Maintenance |
| --- | --- | --- | --- | --- | --- |
| **`alien-signals`** | ~1.5 KB (~400 LOC) | 0 | Yes (`effectScope`) | MIT | Active (powers Vue 3.6) |
| **`@preact/signals-core`** | ~1.7 KB | 0 | No (returns `dispose()`) | MIT | Active, team-backed (Preact) |
| **`@maverick-js/signals`** | ~2 KB | 0 | Yes (`root`, `onDispose`) | MIT | Low-activity / stable |
| **`@vue/reactivity`** | ~6–8 KB | 0 | Yes (`effectScope`) | MIT | Active, team-backed (Vue) |
| **`solid-js/universal`** | ~7–9 KB | 0 | Yes (`createRoot`, `onCleanup`) | MIT | Active, team-backed (Solid) |
| **`Gnim`** (GTK4 + GJS) | small JS/TS | GJS / GTK | Yes (`createRoot`, `onCleanup`) | MIT | Active, solo maintainer (Aylur/AGS); JSX/TS-focused |

**Choice:** `alien-signals` (MIT) — smallest, zero dependencies, built-in `effectScope`, linked-list
tracking (low GC overhead), easy to vendor directly, and pure ES module JS so it runs identically on
GJS or QuickJS-ng.

## Environment

- **Date:** 2026-12-04
- **Machine:** AMD Ryzen 7 3700X (8-core), Fedora Linux 45, kernel `7.3.6-300.fc45.x86_64`
- **Toolchain:** `rustc 1.100.1`, `cargo` release profile (`lto = "thin"`, `strip = true`)
- **Engines tested (headless, no GTK loaded):**
  - **GJS:** system `gjs 1.90.2` (SpiderMonkey)
  - **V8:** Rust crate `v8 158.0.0` (static `librusty_v8.a`)
  - **JavaScriptCore:** system `/lib64/libjavascriptcoregtk-6.0.so.1` via standard JSC C API (`libloading 0.9.1`)
  - **QuickJS-ng:** Rust crate `rquickjs 0.15.0`
  - **Boa:** Rust crate `boa_engine 0.22.0`

## Methodology

Every engine ran the same embedded scripts (removed with the spikes in #137; linked at the last
commit that had them):

- **`fib`, `tables`, `strings`, `closures`:** [`bench.js`](https://github.com/ankurs47/lunebar/blob/a95952e/spikes/language-choice/gjs-pygobject/bench.js)
  (`fib(30)`, copying a 300-key object 5,000×, building/joining 200k uppercased strings, calling an
  arrow closure over 1,000 items 2,000×). One warmup run, then best of 5 runs.
- **`ha300`:** `on_event` with [`event.json`](https://github.com/ankurs47/lunebar/blob/a95952e/spikes/language-choice/gjs-pygobject/event.json) (1.2 KB Home
  Assistant payload parsed via `JSON.parse` + cloning/updating a 300-entity map). 500 warmup
  events, then average over 5,000 events.
- **`alien-signals`:** Real `alien-signals` (`system.mjs` + `index.mjs`) running a diamond graph
  (`s → c1, c2 → sum → effect`). 5,000 warmup updates, then average over 100,000 updates.
- **`host_call`:** 500,000 JS-to-native calls after 10,000 warmup calls (a Rust `f64 → f64` host
  function on V8/JSC/QuickJS-ng/Boa; `GLib.get_monotonic_time()` via GI on GJS).
- **Cold startup:** Median of 10 process spawns (after 1 OS page-cache warmup) that initialize the
  engine, evaluate `alien-signals`, run one reactive update, and exit.
- **Memory:** `Pss` and `Rss` from `/proc/self/smaps_rollup` after loading `bench.js` and
  `alien-signals` and running 200 `ha300` events plus 5,000 signal updates.

## Results

| Metric | **GJS** (1.90.2) | **V8** (`v8` 158) | **JSC** (6.0) | **QuickJS-ng** (`rquickjs` 0.15) | **Boa** (`boa_engine` 0.22) |
| --- | ---: | ---: | ---: | ---: | ---: |
| **Binary size (stripped)** | system (`gjs`/`mozjs`) | 48 MB | 358 KB (+system `libjsc`) | **1.5 MB** | 13 MB |
| **Memory (PSS / RSS)** | 23.6 / 36.5 MB | 24.3 / 26.8 MB | 36.9 / 47.0 MB | **1.9 / 4.3 MB** | 13.6 / 15.9 MB |
| **Cold startup** (median of 10) | 32.4 ms | 8.1 ms | 13.9 ms | **2.3 ms** | 7.7 ms |
| **`fib(30)`** | 10.5 ms | 8.2 ms | **5.5 ms** | 129.9 ms | 647.6 ms |
| **`tables(5000)`** | **38.0 ms** | 114.5 ms | 136.3 ms | 259.3 ms | 1,714.4 ms |
| **`strings(200k)`** | 31.8 ms | **23.9 ms** | 39.2 ms | 90.1 ms | 230.8 ms |
| **`closures(2000)`** | 11.8 ms | **11.6 ms** | 12.1 ms | 395.3 ms | 1,310.1 ms |
| **`ha300`** (JSON + 300-key map) | **11.4 µs** | 34.0 µs | 30.8 µs | 65.0 µs | 457.1 µs |
| **`alien-signals`** (diamond update) | 482 ns | 356 ns | **232 ns** | 8,252 ns (8.3 µs) | 30,995 ns (31.0 µs) |
| **Host call** (JS → native fn) | 171 ns (GLib GI) | **33 ns** | 223 ns | 102 ns | 152 ns |

## Findings

- **QuickJS-ng (`rquickjs`) is the clear lightweight winner.** At **1.9 MB PSS**, **1.5 MB**
  stripped binary, and **2.3 ms** cold startup, it is an order of magnitude smaller than the JIT
  engines while keeping fast JS→Rust calls (**102 ns**, faster than GJS's GI boundary). Its lack of
  a JIT shows up on tight loops (`fib`, `closures`), but real status-bar rates remain negligible:
  **65 µs** per Home Assistant event (~0.13% of one core at 20 events/s) and **8.3 µs** per diamond
  `alien-signals` update (~120k updates/s).
- **Boa (`boa_engine`) loses to QuickJS-ng on every measured metric.** It is 3.7–7× slower across
  workloads, uses **7× more RAM** (13.6 MB vs 1.9 MB PSS), and produces an **8.6× larger binary**
  (13 MB vs 1.5 MB). Its only advantage is being 100% pure Rust with no C compilation.
- **GJS (SpiderMonkey) remains very strong when paired with Vala/GTK.** It leads on object cloning
  (`tables`, `ha300` at 11.4 µs — 3× faster than V8 and JSC), runs `alien-signals` at **482 ns**
  per update, and uses **23.6 MB PSS** (comparable to V8 and significantly leaner than JSC), with
  automatic GObject Introspection bindings for Vala services and GTK4. Its downsides are slower
  cold startup (32.4 ms), a heavy system `mozjs` dependency, and GI/async-context quirks.
- **V8 (`v8`)** matches GJS on RAM (24.3 MB PSS) with the fastest host calls (**33 ns**) and 4×
  faster startup than GJS, at the cost of a **48 MB** binary.
- **JavaScriptCore (`libjavascriptcoregtk-6.0`)** is fastest on `fib` (5.5 ms) and `alien-signals`
  (**232 ns**), with a tiny host binary (358 KB) when dynamically linked against system
  `webkitgtk-6.0`, but has the highest memory footprint (**36.9 MB PSS** / 47.0 MB RSS) and slowest
  host calls (223 ns).

## Does Closure Performance Matter?

`closures(2000)` allocates and immediately discards **2,000,000** closures in a tight loop. JIT
engines inline that away (~6 ns/op); QuickJS-ng actually allocates and invokes each closure (~200 ns
each).

In a fine-grained reactive status bar, closures behave very differently:

- **On mount** (bar startup or opening a dropdown): ~50–300 closures are created once (~**0.06 ms**
  for 300 closures in QuickJS-ng; GTK widget instantiation takes 10–100× longer).
- **On updates:** zero new closures are allocated — `alien-signals` invokes existing computed/effect
  closures directly (**8.3 µs** per full 4-closure diamond in QuickJS-ng, or **0.1%** of a 120 Hz
  frame's 8,333 µs budget).

Closure cost in QuickJS-ng only becomes relevant if user scripts run `.map()`/`.filter()` chains
over thousands of items per frame (e.g., an app launcher or 60 FPS JS visualizer). Boa's cost
(~655 ns/closure, 31 µs/signal update, 457 µs/HA event) is noticeably closer to causing frame drops
on complex dropdown mounts or busy feeds.

## Licensing, Packaging & Static Linking

### Engine licenses (for an MIT-licensed bar)

| Engine | License | Static linking into MIT binary? |
| --- | --- | --- |
| **QuickJS-ng (`rquickjs`)** | MIT | Yes — simplest attribution (single MIT notice); builds offline from C source in ~2 s |
| **V8 (`v8` crate)** | BSD-3-Clause (V8) + MIT (`rusty_v8`) + permissive bundled deps (ICU `Unicode-3.0`, zlib, Abseil `Apache-2.0`, simdutf) | Yes — ship copyright/license notices (`THIRD_PARTY_LICENSES`); no GPL/LGPL |
| **Boa (`boa_engine`)** | MIT OR Unlicense (+ permissive `icu4x`/`temporal_rs` deps) | Yes — pure Rust, zero C build |
| **JavaScriptCore** (`libjavascriptcoregtk-6.0`) | LGPL-2.1+ / BSD | No without LGPL relinking obligations — dynamically link |
| **GJS / SpiderMonkey** | LGPL-2.0+/MIT (GJS), MPL-2.0 (`mozjs`) | Dynamically linked in practice |

### Distro availability (Fedora 45) & what actually gets statically linked

- **V8 on Fedora:** Fedora does not ship a standalone modern `libv8.so`; `v8-*-devel` packages come
  from `nodejs22/24/26` (backed by `libnode.so`), and the only standalone `v8` package (`v8-314`) is
  legacy 3.14. The Rust `v8` crate ignores system packages and statically links a prebuilt
  `librusty_v8.a` (`ldd` shows only `libc`, `libm`, `libgcc_s`), which works well for standalone
  releases (+48 MB binary) but conflicts with official distro packaging rules that forbid
  downloading prebuilt binaries at build time.
- **Static binary reality with `gtk4-rs`:** Rust + QuickJS-ng does **not** produce a fully static
  binary if using GTK4 — `libgtk-4.so`, `libglib-2.0.so`, `libgtk4-layer-shell.so`, and `glibc`
  remain dynamically linked (GTK4 is LGPL and relies on system Mesa/Vulkan/Fontconfig/Pango/icons).
  What it *does* eliminate by statically linking into the binary are **`libgjs`**, **`libmozjs`**
  (the heaviest cross-distro ABI pain point), **`libsoup-3.0`**, and **`libjson-glib`**. Only
  replacing GTK4 with a pure-Rust Wayland toolkit (e.g., Iced / `iced_layershell`) removes the GTK4
  dependency as well, at the cost of GTK's CSS engine, popovers, Pango text shaping, and icon
  themes.

## History: Why Lunebar Left Rust + `mlua` (and What Changes with `rquickjs`)

Lunebar originally prototyped **Rust + `mlua` (Lua 5.4)** (`49bb9fb`, `a128435`) and switched to
**Vala + GJS** in `f3a6718` (PR #82). `mlua` was not dropped for speed (33 ns host calls, 47 µs per
HA300 event); the switch was driven by author familiarity with JS, free GObject Introspection
bindings, and removing the heavy `mlua` runtime machinery.

Comparing those original `mlua` pain points against **Rust + `rquickjs`**:

- **Gone in `rquickjs` (were `mlua`/Lua-specific):**
  - No per-thread `Lua::set_hook`, `coroutine.wrap` pending-marker bugs, or coroutine-misuse guards
    (JS uses native `Promise`s and `async`/`await`).
  - No blocking Lua stdlib (`io.open`, `os.execute`) to replace/sandbox (QuickJS-ng exposes no I/O
    by default).
  - No manual incremental GC scheduling on GLib idle (QuickJS-ng uses deterministic refcounting).
  - Keeps JavaScript (daily language), native `JSON`/`RegExp`/arrow closures, `.d.ts` completion,
    and `alien-signals`.
- **Still present in Rust + `rquickjs` (inherent to Rust + embedded VM + GTK4):**
  - No automatic GObject Introspection — the closed `w.*` widget primitives, `bar.*` services, and
    `.d.ts` definitions must be bound and kept in sync manually.
  - Bridging Tokio (if using Tokio crates like `reqwest`/`zbus`) to `GLib.MainContext` via channels
    / `spawn_local` (avoidable if using `gio-rs` directly on GLib's loop).
  - Rust + `gtk4-rs` + `rquickjs` lifetime ergonomics if Rust is not a daily language.

## Threading Comparison

Both architectures end up with a very similar threading shape:

- **Main thread:** GTK4 + JS runtime + `alien-signals` (zero locking between reactive updates and
  widget mutations).
- **Worker threads:** Blocking/CPU work runs off the main thread — `Lunebar.Pool.run()` (GLib
  thread pool) in Vala, or `tokio::spawn_blocking` / background Tokio runtime + channels in Rust.
- **Key difference:** In Vala, keeping GObjects and JS-visible state off worker threads is enforced
  by convention and tests; in Rust, `Send`/`Sync` enforces it at compile time.

## Async Owner Propagation (`await` vs Generators)

In fine-grained reactivity, an effect or task owns every resource it creates (polls, watches,
widgets) via a synchronous "current owner" global. Across an `await`, the continuation resumes from
the microtask queue with no owner set, orphaning anything created after the first `await`.

- **Stock QuickJS-ng does *not* fix this via `JS_SetPromiseHook`:** verified in `rquickjs-sys`'s
  vendored `quickjs.c` — `JS_PROMISE_HOOK_BEFORE` and `JS_PROMISE_HOOK_AFTER` fire only in
  `js_promise_resolve_thenable_job`, not in `promise_reaction_job` (which runs `.then` callbacks and
  `await` continuations, and for `await` does not even allocate a reaction promise). Confirmed at
  runtime by the probe in the Rust spike (#133, `--test`): across an `await` and a `.then`, the
  hook saw `init` and `resolve` calls but zero `before`/`after`, and the owner was lost.
- **Consequence:** Stock QuickJS-ng requires the same engine-agnostic generator rule (`function*` +
  `yield`) as GJS — or a small (~20-line) patch to `quickjs.c` to attach/restore context in
  `promise_reaction_job` (or explicit context passing).

## Architectural Summary & Recommendation

Assuming **no CPU-intensive workloads in JS** and **no hard requirement for in-process hot reload**:

- **Best embedded JS engine for Rust:** **QuickJS-ng (`rquickjs`) + `alien-signals`**. Nothing else
  in the JS ecosystem beats it for non-CPU workloads (1.9 MB PSS, 1.5 MB binary, 2.3 ms startup,
  102 ns host calls, pure MIT, offline C build). The only non-JS peer is `mlua` (Luau / LuaJIT) if
  stackful coroutines or Lua syntax were preferred over JS.
- **Rust (`gtk4-rs`) + QuickJS-ng + `alien-signals`:** Best choice **greenfield** (or if moving the
  core to Rust) — saves ~20 MB PSS (measured in the Rust spike, #133: 35 MB vs 55 MB for the
  Vala + GJS bar, idle, headless Sway), drops `gjs`/`mozjs`/`libsoup` runtime dependencies, gives
  compile-time thread safety, and enables clean ~2 ms disposable VM reload. Note that without a
  small `quickjs.c` patch, async ownership still uses the same generator pattern as GJS (and the
  `gtk4-rs` ↔ `rquickjs` bridge should use integer widget/callback handles rather than `Persistent`
  in GTK closures to avoid cross-runtime reference cycles).
- **Vala + GJS + `alien-signals`:** Best choice **to keep shipping on the existing Lunebar
  codebase** — already fits well inside the 60–150 MB PSS target, avoids hand-binding every service
  via GIR, and stays in daily-driver languages (JS + C#/Java-like Vala). Rewrite only if the ~20 MB
  RAM savings or dropping `gjs`/`mozjs` outweighs rebuilding the Vala core and bindings.
