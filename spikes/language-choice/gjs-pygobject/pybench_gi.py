# PyGObject: calls into the Vala library, GObject properties and signals via GI (the rest was measured before).
import time, gi
gi.require_version("Lb", "1.0"); gi.require_version("GLib", "2.0")
from gi.repository import GLib, Lb
api = Lb.Api()
def per(label, n, f):
    t = time.perf_counter()
    for i in range(n): f(i)
    print(f"{label:62} {(time.perf_counter() - t) / n * 1e9:8.0f} ns")
per("call into the Vala library (Lb.Api.add_one)", 500000, api.add_one)
per("GLib call", 500000, lambda i: GLib.get_monotonic_time())
def set_text(i): api.props.text = "x" if i & 1 else "y"
per("GObject property set (api.props.text)", 500000, set_text)
got = [0]; api.connect("changed", lambda a, v: got.__setitem__(0, got[0] + 1))
per("Vala signal delivered to a Python handler", 100000, lambda i: api.emit("v"))
