#!/usr/bin/env python3
"""Validate contract/VERSION, contract/host.json, contract/services.json and consumer pins.

Inside the monorepo, running with no arguments also checks js/ and hosts/* consumer pins (pass
--no-consumers to skip them). With --contract-dir <dir>, validates that directory standalone
without consumers unless --check-root <dir> is also supplied.
"""

import argparse
import json
import pathlib
import re
import sys

SEMVER = re.compile(r"^(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)$")

VALID_KINDS = {"function", "request", "opening", "subscription"}
VALID_GROUPS = {
    "engine",
    "core",
    "time",
    "io",
    "dbus",
    "services",
    "widgets",
    "geometry",
    "icons",
    "ipc",
    "app",
    "testing",
}
VALID_WIRE_ARGS = {
    "u32",
    "opt_u32",
    "i64",
    "f64",
    "bool",
    "opt_bool",
    "string",
    "opt_string",
    "strings",
    "string_map",
    "list",
    "value",
    "rest",
}
VALID_FIELD_KINDS = {"constant", "value", "list", "item", "record"}


def read_version(path: pathlib.Path) -> str:
    text = path.read_text(encoding="utf-8").strip()
    if not SEMVER.match(text):
        raise ValueError(f"{path}: {text!r} is not SemVer (MAJOR.MINOR.PATCH)")
    return text


def validate_host(schema: dict, expected_version: str) -> None:
    version = schema.get("contract_version")
    if version != expected_version:
        raise ValueError(
            f"host.json: contract_version {version!r} disagrees with VERSION {expected_version!r}"
        )
    events = set(schema.get("events", {}).keys())
    for name, spec in schema["functions"].items():
        group = spec.get("group")
        kind = spec.get("kind")
        if group not in VALID_GROUPS:
            raise ValueError(f"{name}: unknown group {group!r}")
        if kind not in VALID_KINDS:
            raise ValueError(f"{name}: unknown kind {kind!r}")
        for i, arg in enumerate(spec["args"]):
            if group != "engine" and arg.get("wire") not in VALID_WIRE_ARGS:
                raise ValueError(f"{name} arg {i}: unknown wire type {arg.get('wire')!r}")
            if arg.get("rest") and i != len(spec["args"]) - 1:
                raise ValueError(f"{name}: rest arg must be last")
        if kind in ("function", "request") and "result" not in spec:
            raise ValueError(f"{name}: missing result")
        if kind in ("opening", "subscription"):
            ev = spec.get("events")
            if isinstance(ev, str):
                if ev not in events:
                    raise ValueError(f"{name}: unknown event type {ev!r}")
            elif not isinstance(ev, list) or not ev:
                raise ValueError(f"{name}: events must be a named event or non-empty list")


def validate_services(schema: dict, expected_version: str) -> None:
    version = schema.get("contract_version")
    if version != expected_version:
        raise ValueError(
            f"services.json: contract_version {version!r} disagrees with VERSION {expected_version!r}"
        )
    for sname, sspec in schema["services"].items():
        fields = sspec["fields"]
        items = sspec.get("items", {})
        records = sspec.get("records", {})
        for fname, fspec in fields.items():
            kind = fspec.get("kind", "value")
            if kind not in VALID_FIELD_KINDS:
                raise ValueError(f"{sname}.{fname}: unknown field kind {kind!r}")
            if kind == "list":
                if fspec.get("item") not in items:
                    raise ValueError(f"{sname}.{fname}: unknown item {fspec.get('item')!r}")
            elif kind == "item":
                target = fspec.get("list")
                if target not in fields or fields[target].get("kind") != "list":
                    raise ValueError(f"{sname}.{fname}: unknown list {target!r}")
            elif kind == "record":
                if fspec.get("record") not in records:
                    raise ValueError(f"{sname}.{fname}: unknown record {fspec.get('record')!r}")


def validate_consumers(root: pathlib.Path, expected_version: str) -> None:
    pins = [root / "js" / "CONTRACT_VERSION"]
    hosts_dir = root / "hosts"
    if hosts_dir.is_dir():
        pins.extend(sorted(hosts_dir.glob("*/CONTRACT_VERSION")))
    for pin in pins:
        if not pin.exists():
            raise ValueError(f"missing consumer pin: {pin}")
        pinned = read_version(pin)
        if pinned != expected_version:
            raise ValueError(
                f"{pin.relative_to(root)}: pins {pinned!r} but contract/VERSION is {expected_version!r}"
            )


def validate_dir(contract_dir: pathlib.Path, check_root: pathlib.Path | None = None) -> str:
    version = read_version(contract_dir / "VERSION")
    host_schema = json.loads((contract_dir / "host.json").read_text(encoding="utf-8"))
    services_schema = json.loads((contract_dir / "services.json").read_text(encoding="utf-8"))
    validate_host(host_schema, version)
    validate_services(services_schema, version)
    if check_root is not None:
        validate_consumers(check_root, version)
    return version


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--contract-dir", type=pathlib.Path, default=None)
    parser.add_argument("--check-root", type=pathlib.Path, default=None)
    parser.add_argument("--no-consumers", action="store_true")
    args = parser.parse_args(argv)
    default_dir = pathlib.Path(__file__).resolve().parent
    custom_dir = args.contract_dir is not None
    contract_dir = (args.contract_dir if custom_dir else default_dir).resolve()
    if args.no_consumers:
        root = None
    elif args.check_root is not None:
        root = args.check_root.resolve()
    else:
        root = None if custom_dir else contract_dir.parent
    try:
        validate_dir(contract_dir, check_root=root)
    except ValueError as err:
        print(f"contract: {err}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
