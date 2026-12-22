#!/usr/bin/env python3
"""Fails when a layer includes anything outside its allowlist.

Standard headers have no file extension (`<memory>`), so any `<foo.h>` include is a library or C
header. Quoted includes must start with one of the allowed project prefixes. An allowlist (rather
than a list of banned libraries) means a new dependency cannot slip into a std-only layer.
A layer that wraps libraries lists them with --allow-system (an include prefix such as `glib`).

usage: layer_check.py --allow lunebar/core/ [--allow ...] [--allow-system glib ...] DIR [DIR ...]
"""

import argparse
import pathlib
import re
import sys

INCLUDE = re.compile(r'^\s*#\s*include\s*(<[^>]+>|"[^"]+")')


def violations(
    path: pathlib.Path, allowed: tuple[str, ...], system: tuple[str, ...] = ()
) -> list[str]:
    found = []
    for number, line in enumerate(path.read_text().splitlines(), start=1):
        match = INCLUDE.match(line)
        if match is None:
            continue
        header = match.group(1)[1:-1]
        if match.group(1).startswith("<"):
            ok = "." not in header or header.startswith(system)
        else:
            # A header of its own folder is fine; a path ("../x.hpp") reaches into another layer.
            own_folder = "/" not in header and (path.parent / header).is_file()
            ok = header.startswith(allowed) or own_folder
        if not ok:
            found.append(f"{path}:{number}: {line.strip()}")
    return found


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--allow", action="append", default=[], help="allowed quoted prefix")
    parser.add_argument(
        "--allow-system", action="append", default=[], help="allowed <...> include prefix"
    )
    parser.add_argument("dirs", nargs="+", type=pathlib.Path)
    args = parser.parse_args()

    allowed = tuple(args.allow)
    system = tuple(args.allow_system)
    bad = [
        v
        for root in args.dirs
        for path in sorted(root.rglob("*"))
        if path.suffix in (".hpp", ".cpp")
        for v in violations(path, allowed, system)
    ]
    if bad:
        print("\n".join(bad), file=sys.stderr)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
