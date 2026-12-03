import json, sys, time

def fib(n): return n if n < 2 else fib(n - 1) + fib(n - 2)

def tables(n):
    states = {f"sensor.e{i}": "on" for i in range(1, 301)}
    for j in range(1, n + 1):
        new = {}
        for k, v in states.items(): new[k] = v      # same loop copy as the other engines
        new[f"sensor.e{j % 300 + 1}"] = str(j)
        states = new

def tables_idiomatic(n):
    states = {f"sensor.e{i}": "on" for i in range(1, 301)}
    for j in range(1, n + 1):
        states = {**states, f"sensor.e{j % 300 + 1}": str(j)}

def strings(n):
    parts = []
    for i in range(1, n + 1): parts.append(("item:%d" % i).upper())
    return len(",".join(parts))

def closures(n):
    acc = 0; lst = list(range(1, 1001))
    for _ in range(n):
        m = [None] * len(lst)
        for i, v in enumerate(lst): m[i] = (lambda x: x * 2)(v)
        acc += len(m)
    return acc

def best(f, *a):
    f(*a); b = 1e18
    for _ in range(5):
        t = time.perf_counter(); f(*a); b = min(b, time.perf_counter() - t)
    return b * 1000

for name, f, a in [("fib", fib, (30,)), ("tables", tables, (5000,)), ("tables*", tables_idiomatic, (5000,)),
                   ("strings", strings, (200000,)), ("closures", closures, (2000,))]:
    print(f"{name:10} {best(f, *a):8.1f} ms")

text = open(__file__.rsplit("/", 1)[0] + "/event.json").read()
states = {f"sensor.e{i}": "on" for i in range(1, 301)}
def on_event(states, text):
    t = json.loads(text)["event"]["variables"]["trigger"]
    new = dict(states); new[t["entity_id"]] = (t.get("to_state") or {}).get("state", "unknown"); return new
n = 20000; t = time.perf_counter()
for _ in range(n): on_event(states, text)
print(f"{'ha300':10} {(time.perf_counter() - t) / n * 1e6:8.1f} us per event (json.loads + dict copy)")

def pf(x): return x + 1
t = time.perf_counter()
for i in range(2_000_000): pf(i)
print(f"{'call':10} {(time.perf_counter() - t) / 2e6 * 1e9:8.0f} ns per Python function call")
t = time.perf_counter()
for i in range(2_000_000): abs(i)
print(f"{'':10} {(time.perf_counter() - t) / 2e6 * 1e9:8.0f} ns per call into a C builtin")

import gi
gi.require_version("GLib", "2.0"); gi.require_version("Gtk", "4.0")
from gi.repository import GLib, Gtk
t = time.perf_counter()
for i in range(500_000): GLib.get_monotonic_time()
print(f"{'gi':10} {(time.perf_counter() - t) / 5e5 * 1e9:8.0f} ns per PyGObject call (GLib.get_monotonic_time)")
Gtk.init()
lbl = Gtk.Label()
t = time.perf_counter()
for i in range(200_000): lbl.set_text("x" if i & 1 else "y")
print(f"{'':10} {(time.perf_counter() - t) / 2e5 * 1e9:8.0f} ns per Gtk.Label.set_text (includes GTK's own work)")
