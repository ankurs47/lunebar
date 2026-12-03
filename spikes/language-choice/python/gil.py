# Does a background thread delay the GLib main loop (the GTK thread)? A 10 ms timer records the
# worst gap between ticks while a worker thread runs each kind of load for 3 s.
import json, subprocess, sys, threading, time
import gi
gi.require_version("GLib", "2.0")
from gi.repository import GLib

TEXT = json.dumps([{"id": str(i), "subject": {"title": "x" * 60}, "repository": {"name": "r", "owner": {"login": "o"}}} for i in range(50)] * 4)

def cpu():            # pure Python computation
    end = time.time() + 3; n = 0
    while time.time() < end: n += sum(i * i for i in range(1000))
def parse():          # C code holding the GIL: json.loads of ~40 KB, repeatedly
    end = time.time() + 3
    while time.time() < end: json.loads(TEXT)
def blocking():       # I/O and subprocesses release the GIL
    end = time.time() + 3
    while time.time() < end: subprocess.run(["true"]); time.sleep(0.01)
def idle(): time.sleep(3)

def run(name, work):
    loop = GLib.MainLoop(); gaps = []; last = [time.perf_counter()]
    def tick():
        now = time.perf_counter(); gaps.append(now - last[0] - 0.010); last[0] = now; return True
    GLib.timeout_add(10, tick)
    t = threading.Thread(target=lambda: (work(), GLib.idle_add(loop.quit)))
    t.start(); loop.run(); t.join()
    gaps.sort()
    print(f"{name:9} worst extra delay {max(gaps)*1000:6.2f} ms, 99th percentile {gaps[int(len(gaps)*.99)]*1000:6.2f} ms")

print(sys.version.split()[0], "GIL enabled:", getattr(sys, "_is_gil_enabled", lambda: True)(), "switch interval:", sys.getswitchinterval() * 1000, "ms")
for name, w in [("idle", idle), ("blocking", blocking), ("json", parse), ("cpu", cpu)]: run(name, w)
