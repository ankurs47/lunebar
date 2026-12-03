# GJS spikes

The spikes behind `docs/design/language.md`. Each folder is self-contained; GTK ones run in
headless Sway with `tools/bench/run.sh`. Typelibs and libraries built here are found through
`GI_TYPELIB_PATH` and `LD_LIBRARY_PATH` pointing at the folder.

| Folder | Shows | Run |
| --- | --- | --- |
| `embed/` | One executable: built-in JS and the API typelib as GResources, loaded at startup | `valac --library=lunebar --gir=Lunebar-1.0.gir -C --pkg gtk4 api.vala`, `gi-compile-repository -o Lunebar-1.0.typelib Lunebar-1.0.gir`, `glib-compile-resources --generate-source --target=resources.c lunebar.gresource.xml`, then `valac --vapidir=. --pkg gtk4 --pkg gtk4-layer-shell-0 -X -I/usr/include/gjs-1.0 -X -lgjs -X -lgirepository-2.0 -X -Wl,--export-dynamic gjs.vapi gi.vapi api.vala main.vala resources.c -o lunebar`; run the binary from any directory |
| `reload/` | Reloading a config in embedded GJS: a fresh context per reload fails; re-importing an ES module works but leaks untracked callbacks | Build `host_api.vala` as a library with a typelib, then `host-fresh-context.vala` or `host-module-reimport.vala` against it with `gjs.vapi`; run with `config.js` / `config.mjs` |
| `service-shape/` | A Vala service from GJS: awaitable `async` methods, list models, `notify`; the `double` return bug isolated and its workarounds | Build `svc.vala` as `liblb.so` + `Lb-1.0.typelib`, then `gjs -m test.mjs`, `isolate-double-bug.mjs`, `workarounds.mjs` |
| `ha-js/` | A Home Assistant WebSocket service written straight against libsoup, tested against a mock server | `gjs -m test.js` |
| `double-return-bug/` | Minimal reproduction of the GJS floating-point vfunc return bug, and a drafted upstream issue | `gjs -m repro.js` (prints `5e-324`, should print `1.5`) |
