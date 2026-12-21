#!/usr/bin/env python3
"""Run the JS test suite (`tests/js/**/*.js`) against any lunebar binary.

Usage:
  tests/js/run.py <lunebar-binary> [filter...]

Enforces a 60 s deadline per module, treats exit 77 as skipped (widget tests without a display),
and fails if a module logs an uncaught promise job (`a promise job threw`).
"""

from concurrent.futures import ThreadPoolExecutor
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
JS_DIR = ROOT / "tests" / "js"
HELPERS = {"harness", "tree"}
SKIPPED = 77
UNCAUGHT_JOB = "a promise job threw"
DEADLINE_S = 60


def discover(filters: list[str]) -> list[str]:
    names = sorted(
        p.relative_to(JS_DIR).with_suffix("").as_posix()
        for p in JS_DIR.rglob("*.js")
        if "fixtures" not in p.relative_to(JS_DIR).parts
        and not (p.parent == JS_DIR and p.stem in HELPERS)
    )
    if not filters:
        return names
    return [n for n in names if any(f in n for f in filters)]


def env_for(name: str) -> tuple[dict[str, str], pathlib.Path | None]:
    env = os.environ.copy()
    cleanup: pathlib.Path | None = None
    stem = pathlib.PurePosixPath(name).name
    if stem == "screenshot_example":
        fakes = JS_DIR / "fixtures" / "screenshot"
        notes = pathlib.Path(tempfile.mkdtemp(prefix="lunebar-screenshot-"))
        cleanup = notes
        env["PATH"] = f"{fakes}:{env.get('PATH', '')}"
        env["LUNEBAR_FAKES"] = str(notes)
    elif stem == "dbus_unreachable":
        nowhere = "unix:path=/nonexistent/lunebar-test-bus"
        env["DBUS_SYSTEM_BUS_ADDRESS"] = nowhere
        env["DBUS_SESSION_BUS_ADDRESS"] = nowhere
    elif stem == "env":
        env["GTK_THEME"] = "Adwaita:dark"
    return env, cleanup


def run_one(binary: pathlib.Path, name: str) -> tuple[str, str, str]:
    """Run one JS test module; returns (name, status, log)."""
    path = JS_DIR / f"{name}.js"
    env, cleanup = env_for(name)
    try:
        proc = subprocess.run(
            [str(binary), "--test", str(path)],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            errors="replace",
            env=env,
            timeout=DEADLINE_S,
            check=False,
        )
    except subprocess.TimeoutExpired as exc:
        out = exc.stdout or ""
        if isinstance(out, bytes):
            out = out.decode("utf-8", errors="replace")
        return name, "failed", f"{name} still running after {DEADLINE_S}s, killed:\n{out}"
    finally:
        if cleanup is not None:
            shutil.rmtree(cleanup, ignore_errors=True)

    log = proc.stdout
    if proc.returncode == SKIPPED:
        return name, "skipped", ""
    if proc.returncode != 0:
        return name, "failed", f"{name} failed (exit {proc.returncode}):\n{log}"
    if UNCAUGHT_JOB in log:
        return name, "failed", f"{name} logged an uncaught promise job:\n{log}"
    return name, "passed", ""


def main(argv: list[str]) -> int:
    if not argv or argv[0] in ("-h", "--help"):
        print("usage: tests/js/run.py <lunebar-binary> [filter...]", file=sys.stderr)
        return 2
    binary = pathlib.Path(argv[0]).resolve()
    if not binary.is_file() or not os.access(binary, os.X_OK):
        print(f"not executable: {binary}", file=sys.stderr)
        return 2

    names = discover(argv[1:])
    if not names:
        print("no matching JS tests", file=sys.stderr)
        return 2

    workers = min(len(names), os.cpu_count() or 4)
    with ThreadPoolExecutor(max_workers=workers) as pool:
        results = list(pool.map(lambda n: run_one(binary, n), names))

    passed = skipped = 0
    failures: list[str] = []
    for name, status, log in results:
        if status == "passed":
            passed += 1
        elif status == "skipped":
            skipped += 1
        else:
            failures.append(log)

    for log in failures:
        print(log, file=sys.stderr)
    print(f"js tests: {passed} passed, {skipped} skipped, {len(failures)} failed ({len(names)} total)")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
