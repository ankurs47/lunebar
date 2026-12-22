#!/usr/bin/env python3
"""Generate TypeScript and C++ host bindings from contract/host.json.

Writes:
  - js/lunebar/generated/host_functions.d.ts
  - hosts/cpp/include/lunebar/contract/generated/host_models.hpp
  - hosts/cpp/include/lunebar/contract/generated/host_bindings.hpp

Run from anywhere; with --check, exits non-zero if any generated file is out of date.
Set LUNEBAR_CONTRACT_DIR or pass --contract-dir <dir> to read from another contract checkout.
"""

import argparse
import json
import os
import pathlib
import sys
import textwrap

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import cpp  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parents[2]
DEFAULT_CONTRACT_DIR = ROOT / "contract"
OUT_PATH = ROOT / "js" / "lunebar" / "generated" / "host_functions.d.ts"
CPP_MODELS_PATH = ROOT / "hosts" / "cpp" / "include" / "lunebar" / "contract" / "generated" / "host_models.hpp"
CPP_BINDINGS_PATH = ROOT / "hosts" / "cpp" / "include" / "lunebar" / "contract" / "generated" / "host_bindings.hpp"
PIN_PATHS = [
    ROOT / "js" / "CONTRACT_VERSION",
    ROOT / "hosts" / "cpp" / "CONTRACT_VERSION",
]
HEADER = "// Generated from contract/host.json by tools/schema/host.py. Do not edit by hand."

VALID_KINDS = {"function", "request", "subscription"}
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


def render_doc(indent: str, doc: str | None) -> list[str]:
    if not doc:
        return []
    single = f"{indent}/** {doc} */"
    if len(single) <= 100:
        return [single]
    width = 100 - len(indent) - 3
    wrapped = textwrap.wrap(doc, width=width, break_long_words=False, break_on_hyphens=False)
    return [f"{indent}/**", *[f"{indent} * {line}" for line in wrapped], f"{indent} */"]


def render_interface(name: str, fields: dict, doc: str | None = None) -> list[str]:
    lines = render_doc("", doc)
    lines.append(f"export interface {name} {{")
    for fname, fspec in fields.items():
        lines.extend(render_doc("    ", fspec.get("doc")))
        lines.append(f"    {fname}: {fspec['type']};")
    lines.append("}")
    return lines


def render_union(prefix: str, variants: list[list[str]], indent: str = "") -> list[str]:
    tuples = [f"['{kind}', {payload}]" for kind, payload in variants]
    one_line = f"{indent}{prefix}{' | '.join(tuples)};"
    if len(one_line) <= 100:
        return [one_line]
    lines = [f"{indent}{prefix.rstrip()}"]
    for i, tup in enumerate(tuples):
        end = ";" if i == len(tuples) - 1 else ""
        lines.append(f"{indent}    | {tup}{end}")
    return lines


def format_param(arg: dict) -> str:
    prefix = "..." if arg.get("rest") else ""
    opt = "?" if arg.get("optional") else ""
    return f"{prefix}{arg['name']}{opt}: {arg['ts']}"


def render_function_member(name: str, spec: dict) -> list[str]:
    lines = render_doc("    ", spec.get("doc"))
    params = [format_param(a) for a in spec["args"]]
    one_line = f"    {name}({', '.join(params)}): {spec['result']};"
    if len(one_line) <= 100:
        lines.append(one_line)
        return lines
    lines.append(f"    {name}(")
    for param in params:
        lines.append(f"        {param},")
    lines.append(f"    ): {spec['result']};")
    return lines


def format_args_tuple(args: list[dict], indent: str) -> list[str]:
    parts = [f"{a['name']}: {a['ts']}" for a in args]
    one_line = f"{indent}args: [{', '.join(parts)}];"
    if len(one_line) <= 100:
        return [one_line]
    lines = [f"{indent}args: ["]
    for part in parts:
        lines.append(f"{indent}    {part},")
    lines.append(f"{indent}];")
    return lines


def render_record_member(name: str, spec: dict, tail_key: str, tail_val) -> list[str]:
    lines = render_doc("    ", spec.get("doc"))
    args_parts = [f"{a['name']}: {a['ts']}" for a in spec["args"]]
    args_str = f"[{', '.join(args_parts)}]"

    if isinstance(tail_val, str):
        one_line = f"    {name}: {{ args: {args_str}; {tail_key}: {tail_val} }};"
        if len(one_line) <= 100:
            lines.append(one_line)
            return lines
        lines.append(f"    {name}: {{")
        lines.extend(format_args_tuple(spec["args"], "        "))
        lines.append(f"        {tail_key}: {tail_val};")
        lines.append("    };")
        return lines

    tuples = [f"['{k}', {p}]" for k, p in tail_val]
    union_inline = " | ".join(tuples)
    one_line = f"    {name}: {{ args: {args_str}; {tail_key}: {union_inline} }};"
    if len(one_line) <= 100:
        lines.append(one_line)
        return lines
    lines.append(f"    {name}: {{")
    lines.extend(format_args_tuple(spec["args"], "        "))
    if len(f"        {tail_key}: {union_inline};") <= 100:
        lines.append(f"        {tail_key}: {union_inline};")
    elif len(tail_val) == 1:
        kind, payload = tail_val[0]
        lines.append(f"        {tail_key}: [")
        lines.append(f"            '{kind}',")
        if len(f"            {payload},") > 100 and payload.startswith("{ ") and payload.endswith(" }"):
            lines.append("            {")
            for field in payload[2:-2].split("; "):
                lines.append(f"                {field};")
            lines.append("            },")
        else:
            lines.append(f"            {payload},")
        lines.append("        ];")
    else:
        lines.append(f"        {tail_key}:")
        for tup in tuples:
            lines.append(f"            | {tup}")
        lines[-1] += ";"
    lines.append("    };")
    return lines


def render(schema: dict) -> str:
    blocks: list[list[str]] = [
        [
            HEADER,
            "// The host functions Rust installs as `__host` (host.md), declared once so tsc checks",
            "// every call. Three kinds, as calls.rs registers them: Functions answer at once;",
            "// Requests take `(..., token, callback)` and answer once; Subscriptions take",
            "// `(..., callback)` and return a handle at once, reporting events until closed or ended.",
        ],
    ]

    for tname in ("HandleId", "Token", "CallbackId"):
        tspec = schema["types"][tname]
        block = render_doc("", tspec.get("doc"))
        block.append(f"export type {tname} = {tspec['type']};")
        blocks.append(block)

    for tname, tspec in schema["types"].items():
        if tname in ("HandleId", "Token", "CallbackId"):
            continue
        blocks.append(render_interface(tname, tspec["fields"], tspec.get("doc")))

    blocks.append(
        [
            "/** How a request answers on its callback. */",
            "export type Answer<T> = ['ok', T] | ['err', Failure];",
        ]
    )

    for ename, espec in schema["events"].items():
        block = render_doc("", espec.get("doc"))
        block.extend(render_union(f"export type {ename} = ", espec["variants"]))
        blocks.append(block)

    funcs = schema["functions"]

    fn_lines = [
        "/** The host functions that answer at once. */",
        "export interface Functions {",
    ]
    for name, spec in funcs.items():
        if spec["kind"] == "function":
            fn_lines.extend(render_function_member(name, spec))
    fn_lines.append("}")
    blocks.append(fn_lines)

    req_lines = [
        "/** The host functions that answer once: `name(...args, token, callback)`, through `request`. */",
        "export interface Requests {",
    ]
    for name, spec in funcs.items():
        if spec["kind"] == "request":
            req_lines.extend(render_record_member(name, spec, "result", spec["result"]))
    req_lines.append("}")
    blocks.append(req_lines)

    sub_lines = [
        "/**",
        " * The host functions that return a handle at once: `name(...args, callback)`, through `subscribe`",
        " * (or `open` when the stream reports `ready`/`err`). Each reports `events`.",
        " */",
        "export interface Subscriptions {",
    ]
    for name, spec in funcs.items():
        if spec["kind"] == "subscription":
            sub_lines.extend(render_record_member(name, spec, "events", spec["events"]))
    sub_lines.append("}")
    blocks.append(sub_lines)

    blocks.append(
        [
            "type Called<T extends Record<string, { args: unknown[] }>, Tail extends unknown[], Result> = {",
            "    [N in keyof T]: (...args: [...T[N]['args'], ...Tail]) => Result;",
            "};",
            "",
            "/** The host object, as host.js holds it. */",
            "export type Host = Functions &",
            "    Called<Requests, [token: Token, callback: CallbackId], void> &",
            "    Called<Subscriptions, [callback: CallbackId], HandleId>;",
        ]
    )

    return "\n\n".join("\n".join(b) for b in blocks) + "\n"


def validate(schema: dict) -> None:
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
        if kind == "subscription":
            ev = spec.get("events")
            if isinstance(ev, str):
                if ev not in events:
                    raise ValueError(f"{name}: unknown event type {ev!r}")
            elif not isinstance(ev, list) or not ev:
                raise ValueError(f"{name}: events must be a named event or non-empty list")


def resolve_contract_dir(cli_dir: pathlib.Path | None) -> pathlib.Path:
    if cli_dir is not None:
        return cli_dir
    env_dir = os.environ.get("LUNEBAR_CONTRACT_DIR")
    return pathlib.Path(env_dir) if env_dir else DEFAULT_CONTRACT_DIR


def check_pin(schema: dict) -> None:
    actual = schema.get("contract_version")
    for pin_path in PIN_PATHS:
        if not pin_path.exists():
            continue
        pinned = pin_path.read_text(encoding="utf-8").strip()
        if actual != pinned:
            rel = pin_path.relative_to(ROOT)
            raise ValueError(
                f"{rel} ({pinned!r}) disagrees with host.json contract_version ({actual!r})"
            )


def render_cpp_models(schema: dict) -> str:
    return cpp.render_host_models_hpp(schema)


def render_cpp_bindings(schema: dict) -> str:
    return cpp.render_host_bindings_hpp(schema)


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--contract-dir", type=pathlib.Path, default=None)
    args = parser.parse_args(argv)
    schema_path = resolve_contract_dir(args.contract_dir) / "host.json"
    schema = json.loads(schema_path.read_text(encoding="utf-8"))
    check_pin(schema)
    validate(schema)
    outputs = {
        OUT_PATH: render(schema),
        CPP_MODELS_PATH: render_cpp_models(schema),
        CPP_BINDINGS_PATH: render_cpp_bindings(schema),
    }
    stale = []
    for path, content in outputs.items():
        existing = path.read_text(encoding="utf-8") if path.exists() else None
        if existing != content:
            if args.check:
                stale.append(path)
            else:
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(content, encoding="utf-8")
    if stale:
        for path in stale:
            print(f"stale: {path.relative_to(ROOT)}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
