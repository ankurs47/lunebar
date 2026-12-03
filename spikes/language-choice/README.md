# Language-choice measurements

Sources for "Runtime measurements" in `docs/research/notes.md`. GTK bars are measured in headless
Sway: `tools/bench/run.sh tools/bench/measure.sh <label> 15 30 -- <command>`.

| Folder | Measures | Run |
| --- | --- | --- |
| `one-clock-bars/` | Memory and idle CPU of the same one-clock layer-shell bar in C, C++ (C API and gtkmm), Vala, Zig, Python and GJS | e.g. `gcc -O2 cmin.c -o cmin $(pkg-config --cflags --libs gtk4 gtk4-layer-shell-0)`; Python and GJS need `LD_PRELOAD=/usr/lib64/libgtk4-layer-shell.so` |
| `gjs-pygobject/` | The shared JS workload in GJS, and call costs from GJS and PyGObject into GLib, GTK and a Vala library | Build `lb.vala` as a library with a typelib; `gjs -m gjsbench.js` (inside headless Sway, for the GTK call), `python3 pybench_gi.py` |
| `python/` | The same workload in pure Python (`bench.py`), and the GIL's effect on the GLib loop (`gil.py`) | `python3 bench.py`, `python3 gil.py` |
| `goja/` | The same workload in goja, Go's pure-Go JavaScript engine | `go run .` |
| `vala-http-dbus/` | libsoup HTTP and json-glib from Vala against a local server; D-Bus proxies on the system bus | `valac --pkg libsoup-3.0 server.vala`, `valac --pkg libsoup-3.0 --pkg json-glib-1.0 client.vala`, `valac --pkg gio-2.0 dbus.vala` |
| `zig-cimport/` | Minimal headers showing Zig 0.16's C importer failing on two `_Pragma` operators in one macro | `zig translate-c two.h` |
