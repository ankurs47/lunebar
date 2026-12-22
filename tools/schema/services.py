#!/usr/bin/env python3
"""Generate JS service tables, TypeScript types, and C++ tables from contract/services.json.

Writes:
  - js/lunebar/generated/service_tables.js: runtime tables read by js/lunebar/services/service.js
  - js/lunebar/generated/service_types.d.ts: TypeScript types for svc.js and types/lunebar.d.ts
  - hosts/cpp/include/lunebar/contract/generated/service_tables.hpp: C++ models and metadata tables

Run from anywhere; with --check, exits non-zero if any file is out of date.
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
TABLES_PATH = ROOT / "js" / "lunebar" / "generated" / "service_tables.js"
TYPES_PATH = ROOT / "js" / "lunebar" / "generated" / "service_types.d.ts"
CPP_TABLES_PATH = ROOT / "hosts" / "cpp" / "include" / "lunebar" / "contract" / "generated" / "service_tables.hpp"
PIN_PATHS = [
    ROOT / "js" / "CONTRACT_VERSION",
    ROOT / "hosts" / "cpp" / "CONTRACT_VERSION",
]
HEADER = "// Generated from contract/services.json by tools/schema/services.py. Do not edit by hand."


def js_str(value: str) -> str:
    """Single-quoted JS string literal matching Biome's formatting."""
    if "'" in value and '"' not in value:
        escaped = value.replace("\\", "\\\\")
        return f'"{escaped}"'
    escaped = value.replace("\\", "\\\\").replace("'", "\\'")
    return f"'{escaped}'"


def js_val(value) -> str:
    if value is None:
        return "null"
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, str):
        return js_str(value)
    if isinstance(value, list):
        return "[" + ", ".join(js_val(v) for v in value) + "]"
    if isinstance(value, dict):
        inner = ", ".join(f"{k}: {js_val(v)}" for k, v in value.items())
        return "{ " + inner + " }" if inner else "{}"
    raise TypeError(f"unsupported value: {value!r}")


def format_inline_or_multiline(indent: str, items: list[str], prefix: str, suffix: str) -> list[str]:
    if not items:
        return [f"{indent}{prefix}[]{suffix}"]
    one_line = f"{indent}{prefix}[{', '.join(items)}]{suffix}"
    if len(one_line) <= 100 and "\n" not in one_line:
        return [one_line]
    lines = [f"{indent}{prefix}["]
    for item in items:
        lines.append(f"{indent}    {item},")
    lines.append(f"{indent}]{suffix}")
    return lines


def format_object_entry(indent: str, obj: dict) -> str:
    one_line = js_val(obj)
    if len(indent) + len(one_line) + 1 <= 100:
        return one_line
    parts = ["{"]
    for k, v in obj.items():
        parts.append(f"{indent}    {k}: {js_val(v)},")
    parts.append(f"{indent}}}")
    return "\n".join(parts)


def build_table(service: dict) -> dict:
    """Turn one service schema entry into the runtime Table shape for service.js."""
    fields = []
    item_methods = []
    item_writes = []
    async_item_methods = []
    method_options = []
    seen_options: set[str] = set()

    items_spec = service.get("items", {})
    for fname, fspec in service["fields"].items():
        kind = fspec.get("kind", "value")
        fields.append(
            {
                "name": fname,
                "kind": kind,
                "list": fspec.get("list") if kind == "item" else None,
                "feed": fspec.get("feed"),
                "writable": bool(fspec.get("writable", False)),
            }
        )
        if kind != "list":
            continue
        item_def = items_spec[fspec["item"]]
        overrides = fspec.get("calls", {})
        for ifname, ifspec in item_def["fields"].items():
            if ifspec.get("writable"):
                item_writes.append({"list": fname, "name": ifname})
        for mname, mspec in item_def.get("methods", {}).items():
            call = overrides.get(mname, mspec.get("call", mname))
            entry = {"list": fname, "name": mname, "method": call}
            if mspec.get("async"):
                async_item_methods.append(entry)
            else:
                item_methods.append(entry)
            if "options" in mspec and call not in seen_options:
                seen_options.add(call)
                opt = mspec["options"]
                method_options.append(
                    {"method": call, "api": opt["api"], "strings": list(opt["strings"])}
                )

    methods = []
    async_methods = []
    for mname, mspec in service.get("methods", {}).items():
        if mspec.get("async"):
            async_methods.append(mname)
        else:
            methods.append(mname)
        if "options" in mspec and mname not in seen_options:
            seen_options.add(mname)
            opt = mspec["options"]
            method_options.append(
                {"method": mname, "api": opt["api"], "strings": list(opt["strings"])}
            )

    return {
        "fields": fields,
        "methods": methods,
        "item_methods": item_methods,
        "item_writes": item_writes,
        "async_methods": async_methods,
        "async_item_methods": async_item_methods,
        "holds": list(service.get("holds", {}).keys()),
        "method_options": method_options,
    }


def render_tables(schema: dict) -> str:
    lines = [
        HEADER,
        "",
        "/** @type {Record<string, import('../services/service.js').Table>} */",
        "export const TABLES = {",
    ]
    for sname, sspec in schema["services"].items():
        table = build_table(sspec)
        lines.append(f"    {sname}: {{")
        for key in (
            "fields",
            "methods",
            "item_methods",
            "item_writes",
            "async_methods",
            "async_item_methods",
            "holds",
            "method_options",
        ):
            entries = table[key]
            if key in ("methods", "async_methods", "holds"):
                formatted = [js_str(v) for v in entries]
                lines.extend(format_inline_or_multiline("        ", formatted, f"{key}: ", ","))
            elif not entries:
                lines.append(f"        {key}: [],")
            elif len(entries) == 1:
                one_line = f"        {key}: [{js_val(entries[0])}],"
                if len(one_line) <= 100:
                    lines.append(one_line)
                else:
                    lines.append(f"        {key}: [")
                    lines.append(f"            {format_object_entry('            ', entries[0])},")
                    lines.append("        ],")
            else:
                lines.append(f"        {key}: [")
                for entry in entries:
                    lines.append(f"            {format_object_entry('            ', entry)},")
                lines.append("        ],")
        lines.append("    },")
    lines.append("};")
    return "\n".join(lines) + "\n"


def render_doc(indent: str, doc: str | None) -> list[str]:
    if not doc:
        return []
    single = f"{indent}/** {doc} */"
    if len(single) <= 100:
        return [single]
    width = 100 - len(indent) - 3
    wrapped = textwrap.wrap(doc, width=width, break_long_words=False, break_on_hyphens=False)
    return [f"{indent}/**", *[f"{indent} * {line}" for line in wrapped], f"{indent} */"]


def method_signature(mspec: dict) -> str:
    params = mspec.get("params", "")
    ret = mspec.get("returns", "void")
    if mspec.get("async"):
        ret = f"Promise<{ret}>"
    return f"({params}) => {ret}"


def render_prop(indent: str, name: str, typ: str, doc: str | None = None, optional: bool = False) -> list[str]:
    lines = render_doc(indent, doc)
    opt = "?" if optional else ""
    line = f"{indent}{name}{opt}: {typ};"
    if len(line) <= 100:
        lines.append(line)
        return lines
    # Wrap long object or union types cleanly for Biome.
    if typ.startswith("Signal<{ ") and typ.endswith(" }>"):
        inner = typ[len("Signal<{ ") : -len(" }>")]
        fields = [f.strip() for f in inner.split(";")]
        lines.append(f"{indent}{name}{opt}: Signal<{{")
        for f in fields:
            lines.append(f"{indent}    {f};")
        lines.append(f"{indent}}}>;")
        return lines
    lines.append(line)
    return lines


def render_interface(name: str, props: list[tuple[str, str, str | None, bool]], doc: str | None = None) -> list[str]:
    lines = render_doc("", doc)
    lines.append(f"export interface {name} {{")
    for pname, ptype, pdoc, opt in props:
        lines.extend(render_prop("    ", pname, ptype, pdoc, opt))
    lines.append("}")
    return lines


def render_types(schema: dict) -> str:
    blocks: list[list[str]] = [
        [HEADER, "", "import type { Signal, Writable } from '../reactive/signal.js';"],
    ]

    for tname, tspec in schema.get("types", {}).items():
        if "type" in tspec:
            block = render_doc("", tspec.get("doc"))
            line = f"export type {tname} = {tspec['type']};"
            if len(line) <= 100 or " | " not in tspec["type"]:
                block.append(line)
            else:
                parts = tspec["type"].split(" | ")
                block.append(f"export type {tname} =")
                for i, part in enumerate(parts):
                    end = ";" if i == len(parts) - 1 else ""
                    block.append(f"    | {part}{end}")
            blocks.append(block)
        else:
            props = [
                (fname, fspec["type"], fspec.get("doc"), bool(fspec.get("optional", False)))
                for fname, fspec in tspec["fields"].items()
            ]
            blocks.append(render_interface(tname, props, tspec.get("doc")))

    service_entries: list[tuple[str, str, str | None, bool]] = []
    for sname, sspec in schema["services"].items():
        for rname, rspec in sspec.get("records", {}).items():
            props = [
                (fname, f"Signal<{fspec['type']}>", fspec.get("doc"), False)
                for fname, fspec in rspec["fields"].items()
            ]
            blocks.append(render_interface(rname, props, rspec.get("doc")))

        for iname, ispec in sspec.get("items", {}).items():
            props: list[tuple[str, str, str | None, bool]] = []
            for fname, fspec in ispec["fields"].items():
                if fname == "id":
                    ftype = fspec["type"]
                else:
                    wrapper = "Writable" if fspec.get("writable") else "Signal"
                    ftype = f"{wrapper}<{fspec['type']}>"
                props.append((fname, ftype, fspec.get("doc"), bool(fspec.get("optional", False))))
            for mname, mspec in ispec.get("methods", {}).items():
                props.append((mname, method_signature(mspec), mspec.get("doc"), False))
            blocks.append(render_interface(iname, props, ispec.get("doc")))

        fields_spec = sspec["fields"]
        sprops: list[tuple[str, str, str | None, bool]] = []
        for fname, fspec in fields_spec.items():
            kind = fspec.get("kind", "value")
            if kind == "constant":
                ftype = fspec["type"]
            elif kind == "list":
                ftype = f"Signal<{fspec['item']}[]>"
            elif kind == "item":
                item_name = fields_spec[fspec["list"]]["item"]
                ftype = f"Signal<{item_name} | null>"
            elif kind == "record":
                ftype = fspec["record"]
            else:
                wrapper = "Writable" if fspec.get("writable") else "Signal"
                ftype = f"{wrapper}<{fspec['type']}>"
            sprops.append((fname, ftype, fspec.get("doc"), False))
        for mname, mspec in sspec.get("methods", {}).items():
            sprops.append((mname, method_signature(mspec), mspec.get("doc"), False))
        holds = sspec.get("holds", {})
        if holds:
            intents = " | ".join(js_str(h) for h in holds)
            hold_doc = "; ".join(holds.values()) if len(holds) > 1 else next(iter(holds.values()))
            sprops.append(("hold", f"(intent: {intents}) => void", hold_doc, False))
        blocks.append(render_interface(sspec["type"], sprops, sspec.get("doc")))
        service_entries.append((sname, sspec["type"], None, False))

    blocks.append(render_interface("BuiltinServices", service_entries))
    return "\n\n".join("\n".join(b) for b in blocks) + "\n"


def validate(schema: dict) -> None:
    """Catch broken references inside contract/services.json early."""
    for sname, sspec in schema["services"].items():
        fields = sspec["fields"]
        items = sspec.get("items", {})
        records = sspec.get("records", {})
        for fname, fspec in fields.items():
            kind = fspec.get("kind", "value")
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
                f"{rel} ({pinned!r}) disagrees with services.json contract_version ({actual!r})"
            )


def render_cpp_tables(schema: dict) -> str:
    return cpp.render_service_tables_hpp(schema)


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--contract-dir", type=pathlib.Path, default=None)
    args = parser.parse_args(argv)
    schema_path = resolve_contract_dir(args.contract_dir) / "services.json"
    schema = json.loads(schema_path.read_text(encoding="utf-8"))
    check_pin(schema)
    validate(schema)
    outputs = {
        TABLES_PATH: render_tables(schema),
        TYPES_PATH: render_types(schema),
        CPP_TABLES_PATH: render_cpp_tables(schema),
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
