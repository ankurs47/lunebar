"""C++23 schema code generators shared by tools/schema/host.py and tools/schema/services.py."""

import re

CPP_KEYWORDS = {
    "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "bool", "break",
    "case", "catch", "char", "char8_t", "char16_t", "char32_t", "class", "compl", "concept",
    "const", "consteval", "constexpr", "constinit", "const_cast", "continue", "co_await",
    "co_return", "co_yield", "decltype", "default", "delete", "do", "double", "dynamic_cast",
    "else", "enum", "explicit", "export", "extern", "false", "float", "for", "friend", "goto",
    "if", "inline", "int", "long", "mutable", "namespace", "new", "noexcept", "not", "not_eq",
    "nullptr", "operator", "or", "or_eq", "private", "protected", "public", "register",
    "reinterpret_cast", "requires", "return", "short", "signed", "sizeof", "static",
    "static_assert", "static_cast", "struct", "switch", "template", "this", "thread_local",
    "throw", "true", "try", "typedef", "typeid", "typename", "union", "unsigned", "using",
    "virtual", "void", "volatile", "wchar_t", "while", "xor", "xor_eq",
}

WIRE_CPP_TYPES = {
    "u32": "std::uint32_t",
    "opt_u32": "std::optional<std::uint32_t>",
    "i64": "std::int64_t",
    "f64": "double",
    "bool": "bool",
    "opt_bool": "std::optional<bool>",
    "string": "std::string",
    "opt_string": "std::optional<std::string>",
    "strings": "std::vector<std::string>",
    "string_map": "std::vector<std::pair<std::string, std::string>>",
    "list": "std::span<const ::lunebar::contract::Value>",
    "value": "const ::lunebar::contract::Value&",
    "rest": "std::span<const ::lunebar::contract::Value>",
}

WIRE_PARSE_METHODS = {
    "u32": "u32",
    "opt_u32": "opt_u32",
    "i64": "i64",
    "f64": "f64",
    "bool": "bool_val",
    "opt_bool": "opt_bool",
    "string": "string",
    "opt_string": "opt_string",
    "strings": "strings",
    "string_map": "string_map",
    "list": "list",
    "value": "get",
    "rest": "rest",
}


# A request returns a lazy Task that outlives the synchronous call, so it must own its arguments.
REQUEST_CPP_TYPES = {
    **WIRE_CPP_TYPES,
    "list": "::lunebar::contract::ValueArray",
    "value": "::lunebar::contract::Value",
    "rest": "::lunebar::contract::ValueArray",
}


def cpp_ident(name: str) -> str:
    return f"{name}_" if name in CPP_KEYWORDS else name


def cpp_str(value: str) -> str:
    escaped = value.replace("\\", "\\\\").replace('"', '\\"')
    return f'"{escaped}"'


def pascal_case(name: str) -> str:
    parts = [p for p in re.split(r"[^a-zA-Z0-9]+", name) if p]
    return "".join(p[0].upper() + p[1:] for p in parts)


def _parse_inline_object(ts_body: str) -> list[tuple[str, str]]:
    """Parse `{ a: number; b: string }` into [(field_name, field_ts), ...]."""
    inner = ts_body.strip()[1:-1].strip()
    out: list[tuple[str, str]] = []
    for part in inner.split(";"):
        part = part.strip()
        if not part:
            continue
        fname, ftype = part.split(":", 1)
        out.append((fname.strip(), ftype.strip()))
    return out


def _is_string_literal_union(ts_type: str) -> list[str] | None:
    parts = [p.strip() for p in ts_type.split("|")]
    literals: list[str] = []
    for p in parts:
        if len(p) >= 2 and p[0] == "'" and p[-1] == "'":
            literals.append(p[1:-1])
        else:
            return None
    return literals if literals else None


def map_ts_type(
    ts_type: str,
    known_types: set[str],
    owner_name: str,
    field_name: str,
    nested_structs: list[tuple[str, list[tuple[str, str]]]],
    *,
    optional: bool = False,
) -> tuple[str, bool]:
    """Map a schema TS field type to (cpp_type, is_optional_or_nullable)."""
    ts = ts_type.strip()
    nullable = False
    if ts.endswith(" | null"):
        nullable = True
        ts = ts[: -len(" | null")].strip()
    elif ts.endswith(" | undefined"):
        nullable = True
        ts = ts[: -len(" | undefined")].strip()

    if ts.startswith("{") and ts.endswith("}[]"):
        nested_name = pascal_case(field_name[:-1] if field_name.endswith("s") else field_name)
        nested_structs.append((nested_name, _parse_inline_object(ts[:-2])))
        cpp_t = f"std::vector<{owner_name}::{nested_name}>"
    elif ts.startswith("{") and ts.endswith("}"):
        nested_name = pascal_case(field_name)
        nested_structs.append((nested_name, _parse_inline_object(ts)))
        cpp_t = f"{owner_name}::{nested_name}"
    elif ts == "boolean":
        cpp_t = "bool"
    elif ts == "number":
        cpp_t = "double"
    elif ts == "string":
        cpp_t = "std::string"
    elif ts == "HandleId":
        cpp_t = "std::uint32_t"
    elif ts == "unknown":
        cpp_t = "Value"
    elif ts == "Record<string, string>":
        cpp_t = "std::vector<std::pair<std::string, std::string>>"
    elif ts == "Record<string, unknown>":
        cpp_t = "ValueObject"
    elif ts == "string[]":
        cpp_t = "std::vector<std::string>"
    elif ts.endswith("[]") and ts[:-2] in known_types:
        cpp_t = f"std::vector<{ts[:-2]}>"
    elif ts in known_types:
        cpp_t = ts
    elif _is_string_literal_union(ts) is not None:
        cpp_t = "std::string"
    else:
        raise ValueError(f"unsupported C++ schema type {ts_type!r} on {owner_name}.{field_name}")

    wrap_opt = nullable or optional
    if wrap_opt:
        cpp_t = f"std::optional<{cpp_t}>"
    return cpp_t, wrap_opt


def _render_struct_body(
    struct_name: str,
    fields: list[tuple[str, str, bool, bool]],
    nested_structs: list[tuple[str, list[tuple[str, str]]]],
    known_types: set[str],
) -> tuple[list[str], list[str], list[str]]:
    """Return (struct_decl_lines, fwd_decl_lines, conv_impl_lines)."""
    decl = [f"struct {struct_name} {{"]
    fwd: list[str] = []
    impl: list[str] = []

    for nested_name, nfields in nested_structs:
        decl.append(f"    struct {nested_name} {{")
        resolved_nested: list[tuple[str, str, bool]] = []
        for nfname, nftype in nfields:
            ncpp, _ = map_ts_type(nftype, known_types, f"{struct_name}::{nested_name}", nfname, [])
            ident = cpp_ident(nfname)
            init = "{}" if ncpp in ("bool", "double", "std::uint32_t", "std::int64_t") else ""
            decl.append(f"        {ncpp} {ident}{init};")
            resolved_nested.append((nfname, ncpp, False))
        decl.append("")
        decl.append(f"        [[nodiscard]] bool operator==(const {nested_name}&) const = default;")
        decl.append("    };")
        decl.append("")

        qual = f"{struct_name}::{nested_name}"
        fwd.append(f"[[nodiscard]] inline Value to_value(const {qual}& v);")
        fwd.append(
            f"[[nodiscard]] inline {qual} from_value(const Value& v, "
            f"std::type_identity<{qual}>, std::string_view ctx);"
        )
        impl.extend(_render_struct_conversions(qual, [(n, t, False) for n, t, _ in resolved_nested]))

    for fname, cpp_t, _, _ in fields:
        ident = cpp_ident(fname)
        init = "{}" if cpp_t in ("bool", "double", "std::uint32_t", "std::int64_t") else ""
        decl.append(f"    {cpp_t} {ident}{init};")

    decl.append("")
    decl.append(f"    [[nodiscard]] bool operator==(const {struct_name}&) const = default;")
    decl.append("};")

    fwd.append(f"[[nodiscard]] inline Value to_value(const {struct_name}& v);")
    fwd.append(
        f"[[nodiscard]] inline {struct_name} from_value(const Value& v, "
        f"std::type_identity<{struct_name}>, std::string_view ctx);"
    )
    impl.extend(_render_struct_conversions(struct_name, [(n, t, opt) for n, t, _, opt in fields]))

    return decl, fwd, impl


def _render_struct_conversions(
    qual_name: str, fields: list[tuple[str, str, bool]]
) -> list[str]:
    """Emit inline to_value and from_value for a struct. `fields` is (json_name, cpp_type, omit_if_nullopt)."""
    lines = [f"[[nodiscard]] inline Value to_value(const {qual_name}& v) {{"]
    has_optional_omit = any(omit for _, _, omit in fields)
    if has_optional_omit:
        lines.append("    ValueObject out;")
        lines.append(f"    out.reserve({len(fields)});")
        for fname, _, omit in fields:
            ident = cpp_ident(fname)
            if omit:
                lines.append(f"    if (v.{ident}.has_value()) {{")
                lines.append(f"        out.emplace_back({cpp_str(fname)}, to_value(*v.{ident}));")
                lines.append("    }")
            else:
                lines.append(f"    out.emplace_back({cpp_str(fname)}, to_value(v.{ident}));")
        lines.append("    return Value::object(std::move(out));")
    else:
        lines.append("    return Value::object({")
        for fname, _, _ in fields:
            ident = cpp_ident(fname)
            lines.append(f"        {{{cpp_str(fname)}, to_value(v.{ident})}},")
        lines.append("    });")
    lines.append("}")
    lines.append("")

    lines.append(
        f"[[nodiscard]] inline {qual_name} from_value(const Value& v, "
        f"std::type_identity<{qual_name}>, std::string_view ctx) {{"
    )
    lines.append("    if (v.as_object() == nullptr) {")
    lines.append(
        '        fail_host(HostErrorKind::Invalid, "{}: expected an object, got {}", ctx, v.kind());'
    )
    lines.append("    }")
    lines.append(f"    return {qual_name}{{")
    for fname, cpp_t, _ in fields:
        ident = cpp_ident(fname)
        field_ctx = cpp_str(f"{qual_name}.{fname}")
        lines.append(
            f"        .{ident} = from_value_as<{cpp_t}>(v.get({cpp_str(fname)}), {field_ctx}),"
        )
    lines.append("    };")
    lines.append("}")
    lines.append("")
    return lines


def render_host_models_hpp(schema: dict) -> str:
    """Render hosts/cpp/include/lunebar/contract/generated/host_models.hpp."""
    version = schema.get("contract_version", "0.0.0")
    funcs = schema["functions"]
    engine_fns = [name for name, spec in funcs.items() if spec["group"] == "engine"]
    all_fns = list(funcs.keys())

    struct_types = {
        tname: tspec
        for tname, tspec in schema["types"].items()
        if "fields" in tspec
    }
    known_types = set(struct_types.keys())

    lines = [
        "// Generated from contract/host.json by tools/schema/host.py. Do not edit by hand.",
        "#pragma once",
        "",
        '#include "lunebar/contract/convert.hpp"',
        "",
        "#include <array>",
        "#include <cstdint>",
        "#include <optional>",
        "#include <string>",
        "#include <string_view>",
        "#include <type_traits>",
        "#include <utility>",
        "#include <vector>",
        "",
        "namespace lunebar::contract::models {",
        "",
        "using ::lunebar::contract::from_value;",
        "using ::lunebar::contract::to_value;",
        "",
        f"inline constexpr std::string_view kContractVersion = {cpp_str(version)};",
        "",
        f"inline constexpr std::array<std::string_view, {len(engine_fns)}> kEngineFunctions = {{",
    ]
    for name in engine_fns:
        lines.append(f"    {cpp_str(name)},")
    lines.append("};")
    lines.append("")
    lines.append(
        f"inline constexpr std::array<std::string_view, {len(all_fns)}> kAllHostFunctions = {{"
    )
    for name in all_fns:
        lines.append(f"    {cpp_str(name)},")
    lines.append("};")
    lines.append("")

    decls: list[str] = []
    fwds: list[str] = []
    impls: list[str] = []

    for tname, tspec in struct_types.items():
        nested: list[tuple[str, list[tuple[str, str]]]] = []
        fields: list[tuple[str, str, bool, bool]] = []
        for fname, fspec in tspec["fields"].items():
            ts = fspec["type"]
            opt_omit = ts.endswith(" | undefined") or bool(fspec.get("optional", False))
            cpp_t, is_opt = map_ts_type(
                ts, known_types, tname, fname, nested, optional=bool(fspec.get("optional", False))
            )
            fields.append((fname, cpp_t, is_opt, opt_omit))
        d, f, im = _render_struct_body(tname, fields, nested, known_types)
        decls.extend(d)
        decls.append("")
        fwds.extend(f)
        impls.extend(im)

    lines.extend(decls)
    lines.extend(fwds)
    lines.append("")
    lines.extend(impls)
    lines.append("} // namespace lunebar::contract::models")
    lines.append("")
    return "\n".join(lines)


def render_host_bindings_hpp(schema: dict) -> str:
    """Render hosts/cpp/include/lunebar/contract/generated/host_bindings.hpp."""
    funcs = schema["functions"]
    by_group: dict[str, list[tuple[str, dict]]] = {}
    for name, spec in funcs.items():
        group = spec["group"]
        if group == "engine":
            continue
        by_group.setdefault(group, []).append((name, spec))

    lines = [
        "// Generated from contract/host.json by tools/schema/host.py. Do not edit by hand.",
        "#pragma once",
        "",
        '#include "lunebar/contract/engine.hpp"',
        '#include "lunebar/contract/resource.hpp"',
        '#include "lunebar/contract/value.hpp"',
        '#include "lunebar/core/task.hpp"',
        "",
        "#include <cstdint>",
        "#include <functional>",
        "#include <memory>",
        "#include <optional>",
        "#include <span>",
        "#include <stop_token>",
        "#include <string>",
        "#include <string_view>",
        "#include <utility>",
        "#include <vector>",
        "",
        "namespace lunebar::contract::bindings {",
        "",
        "/// Stream callback emitter passed to subscription handlers.",
        "struct EventEmitter {",
        "    std::move_only_function<void(std::string_view, ::lunebar::contract::Value)> send;",
        "",
        "    void emit(std::string_view kind, ::lunebar::contract::Value payload) {",
        "        if (send) {",
        "            send(kind, std::move(payload));",
        "        }",
        "    }",
        "};",
        "",
    ]

    for group in sorted(by_group.keys()):
        gfuncs = by_group[group]
        lines.append(f"namespace {cpp_ident(group)} {{")
        lines.append("")
        lines.append("class Handlers {")
        lines.append("public:")
        lines.append("    virtual ~Handlers() = default;")
        lines.append("")
        for name, spec in gfuncs:
            kind = spec["kind"]
            params: list[str] = []
            for arg in spec["args"]:
                wire = arg["wire"]
                types = REQUEST_CPP_TYPES if kind == "request" else WIRE_CPP_TYPES
                params.append(f"{types[wire]} {cpp_ident(arg['name'])}")
            if kind == "function":
                ret = "::lunebar::contract::Value"
            elif kind == "request":
                params.append("std::stop_token stop")
                ret = "::lunebar::core::Task<::lunebar::contract::Value>"
            elif kind == "subscription":
                params.append("EventEmitter events")
                ret = "std::unique_ptr<::lunebar::contract::Resource>"
            else:
                raise ValueError(f"unknown kind {kind!r} on {name}")
            lines.append(f"    virtual {ret} {cpp_ident(name)}({', '.join(params)}) = 0;")
        lines.append("};")
        lines.append("")
        lines.append("template <typename Registrar>")
        lines.append("void register_handlers(Registrar& reg, Handlers& handlers) {")
        for name, spec in gfuncs:
            kind = spec["kind"]
            args = spec["args"]
            raw_param = "raw_args" if args else "/*raw_args*/"
            if kind == "function":
                lines.append(
                    f"    reg.register_function({cpp_str(name)}, "
                    f"[&handlers](std::span<const ::lunebar::contract::Value> {raw_param}) "
                    "-> ::lunebar::contract::Value {"
                )
            elif kind == "request":
                lines.append(
                    f"    reg.register_request({cpp_str(name)}, "
                    f"[&handlers](std::span<const ::lunebar::contract::Value> {raw_param}, "
                    "std::stop_token stop) -> ::lunebar::core::Task<::lunebar::contract::Value> {"
                )
            elif kind == "subscription":
                lines.append(
                    f"    reg.register_subscription({cpp_str(name)}, "
                    f"[&handlers](std::span<const ::lunebar::contract::Value> {raw_param}, "
                    "EventEmitter events) -> std::unique_ptr<::lunebar::contract::Resource> {"
                )
            if args:
                lines.append(
                    f"        const ::lunebar::contract::Args wire_args({cpp_str(name)}, raw_args);"
                )
            call_args: list[str] = []
            for i, arg in enumerate(args):
                aname = cpp_ident(arg["name"])
                wire = arg["wire"]
                method = WIRE_PARSE_METHODS[wire]
                if wire == "value" and kind == "request":
                    lines.append(f"        auto {aname} = wire_args.{method}({i});")
                    call_args.append(f"std::move({aname})")
                elif wire == "value":
                    lines.append(f"        const auto& {aname} = wire_args.{method}({i});")
                    call_args.append(aname)
                elif wire in ("list", "rest") and kind == "request":
                    lines.append(f"        const auto {aname}_view = wire_args.{method}({i});")
                    lines.append(
                        f"        ::lunebar::contract::ValueArray {aname}"
                        f"({aname}_view.begin(), {aname}_view.end());"
                    )
                    call_args.append(f"std::move({aname})")
                elif wire in ("list", "rest", "u32", "i64", "f64", "bool"):
                    lines.append(f"        const auto {aname} = wire_args.{method}({i});")
                    call_args.append(aname)
                else:
                    lines.append(f"        auto {aname} = wire_args.{method}({i});")
                    call_args.append(f"std::move({aname})")
            if kind == "request":
                call_args.append("std::move(stop)")
            elif kind == "subscription":
                call_args.append("std::move(events)")
            lines.append(f"        return handlers.{cpp_ident(name)}({', '.join(call_args)});")
            lines.append("    });")
        lines.append("}")
        lines.append("")
        lines.append(f"}} // namespace {cpp_ident(group)}")
        lines.append("")

    lines.append("} // namespace lunebar::contract::bindings")
    lines.append("")
    return "\n".join(lines)


def _render_enum_type(name: str, literals: list[str]) -> list[str]:
    lines = [f"enum class {name} : std::uint8_t {{"]
    for lit in literals:
        lines.append(f"    {pascal_case(lit)},")
    lines.append("};")
    lines.append("")
    lines.append(f"[[nodiscard]] constexpr std::string_view to_string({name} v) noexcept {{")
    lines.append("    switch (v) {")
    for lit in literals:
        lines.append(f"    case {name}::{pascal_case(lit)}:")
        lines.append(f"        return {cpp_str(lit)};")
    lines.append("    }")
    lines.append("    std::unreachable();")
    lines.append("}")
    lines.append("")
    lines.append(f"[[nodiscard]] inline Value to_value({name} v) {{")
    lines.append("    return Value(to_string(v));")
    lines.append("}")
    lines.append("")
    lines.append(
        f"[[nodiscard]] inline {name} from_value(const Value& v, "
        f"std::type_identity<{name}>, std::string_view ctx) {{"
    )
    lines.append("    auto s = v.as_str();")
    lines.append("    if (!s.has_value()) {")
    lines.append(
        '        fail_host(HostErrorKind::Invalid, "{}: expected a string, got {}", ctx, v.kind());'
    )
    lines.append("    }")
    for lit in literals:
        lines.append(f"    if (*s == {cpp_str(lit)}) {{")
        lines.append(f"        return {name}::{pascal_case(lit)};")
        lines.append("    }")
    lines.append(
        f'    fail_host(HostErrorKind::Invalid, "{{}}: invalid {name} value {{}}", ctx, *s);'
    )
    lines.append("}")
    lines.append("")
    return lines


def render_service_tables_hpp(schema: dict) -> str:
    """Render hosts/cpp/include/lunebar/contract/generated/service_tables.hpp."""
    version = schema.get("contract_version", "0.0.0")
    shared_types = schema.get("types", {})

    known_types: set[str] = set(shared_types.keys())
    for sspec in schema["services"].values():
        known_types.update(sspec.get("records", {}).keys())
        known_types.update(sspec.get("items", {}).keys())

    lines = [
        "// Generated from contract/services.json by tools/schema/services.py. Do not edit by hand.",
        "#pragma once",
        "",
        '#include "lunebar/contract/convert.hpp"',
        "",
        "#include <array>",
        "#include <cstdint>",
        "#include <optional>",
        "#include <span>",
        "#include <string>",
        "#include <string_view>",
        "#include <type_traits>",
        "#include <utility>",
        "#include <vector>",
        "",
        "namespace lunebar::contract::services {",
        "",
        "using ::lunebar::contract::from_value;",
        "using ::lunebar::contract::to_value;",
        "",
        f"inline constexpr std::string_view kContractVersion = {cpp_str(version)};",
        "",
    ]

    # 1. Shared enums and structs from schema["types"]
    enum_lines: list[str] = []
    decls: list[str] = []
    fwds: list[str] = []
    impls: list[str] = []

    for tname, tspec in shared_types.items():
        if "type" in tspec:
            literals = _is_string_literal_union(tspec["type"])
            if literals is None:
                raise ValueError(f"unsupported top-level service type alias {tname}: {tspec['type']!r}")
            enum_lines.extend(_render_enum_type(tname, literals))
        else:
            nested: list[tuple[str, list[tuple[str, str]]]] = []
            fields: list[tuple[str, str, bool, bool]] = []
            for fname, fspec in tspec["fields"].items():
                opt_omit = bool(fspec.get("optional", False))  # type only: services always emit every key
                cpp_t, is_opt = map_ts_type(
                    fspec["type"], known_types, tname, fname, nested, optional=opt_omit
                )
                fields.append((fname, cpp_t, is_opt, False))
            d, f, im = _render_struct_body(tname, fields, nested, known_types)
            decls.extend(d)
            decls.append("")
            fwds.extend(f)
            impls.extend(im)

    # 2. Service records and items
    for sspec in schema["services"].values():
        for rname, rspec in sspec.get("records", {}).items():
            nested = []
            fields = []
            for fname, fspec in rspec["fields"].items():
                opt_omit = bool(fspec.get("optional", False))  # type only: services always emit every key
                cpp_t, is_opt = map_ts_type(
                    fspec["type"], known_types, rname, fname, nested, optional=opt_omit
                )
                fields.append((fname, cpp_t, is_opt, False))
            d, f, im = _render_struct_body(rname, fields, nested, known_types)
            decls.extend(d)
            decls.append("")
            fwds.extend(f)
            impls.extend(im)

        for iname, ispec in sspec.get("items", {}).items():
            nested = []
            fields = []
            for fname, fspec in ispec["fields"].items():
                opt_omit = bool(fspec.get("optional", False))  # type only: services always emit every key
                cpp_t, is_opt = map_ts_type(
                    fspec["type"], known_types, iname, fname, nested, optional=opt_omit
                )
                fields.append((fname, cpp_t, is_opt, False))
            d, f, im = _render_struct_body(iname, fields, nested, known_types)
            decls.extend(d)
            decls.append("")
            fwds.extend(f)
            impls.extend(im)

    lines.extend(enum_lines)
    lines.extend(decls)
    lines.extend(fwds)
    lines.append("")
    lines.extend(impls)

    # 3. Metadata tables matching Rust's service_tables.rs
    lines.extend([
        "enum class FieldKind : std::uint8_t {",
        "    Constant,",
        "    Value,",
        "    List,",
        "    Item,",
        "    Record,",
        "};",
        "",
        "struct FieldSpec {",
        "    std::string_view name;",
        "    FieldKind kind;",
        "    std::string_view list_target;",
        "    std::string_view feed;",
        "    bool writable;",
        "};",
        "",
        "struct ShapeSpec {",
        "    std::string_view field;",
        "    std::span<const std::string_view> required;",
        "    std::span<const std::string_view> optional;",
        "};",
        "",
        "struct ServiceTable {",
        "    std::string_view name;",
        "    std::span<const FieldSpec> fields;",
        "    std::span<const std::string_view> holds;",
        "    std::span<const ShapeSpec> shapes;",
        "};",
        "",
        "namespace tables {",
        "",
    ])

    all_table_refs: list[str] = []
    for sname, sspec in schema["services"].items():
        prefix = f"k_{sname}"
        fields_spec = sspec["fields"]
        holds = list(sspec.get("holds", {}).keys())

        lines.append(f"inline constexpr std::array<FieldSpec, {len(fields_spec)}> {prefix}_fields = {{{{")
        for fname, fspec in fields_spec.items():
            kind = fspec.get("kind", "value")
            kind_enum = f"FieldKind::{pascal_case(kind)}"
            list_target = fspec.get("list", "") if kind == "item" else ""
            feed = fspec.get("feed") or ""
            writable = "true" if fspec.get("writable") else "false"
            lines.append(
                f"    {{{cpp_str(fname)}, {kind_enum}, {cpp_str(list_target)}, {cpp_str(feed)}, {writable}}},"
            )
        lines.append("}};")

        if holds:
            lines.append(
                f"inline constexpr std::array<std::string_view, {len(holds)}> {prefix}_holds = {{"
                + ", ".join(cpp_str(h) for h in holds)
                + "};"
            )

        shape_entries: list[tuple[str, str, str]] = []
        for fname, fspec in fields_spec.items():
            kind = fspec.get("kind", "value")
            if kind == "list":
                shape_fields = sspec["items"][fspec["item"]]["fields"]
            elif kind == "record":
                shape_fields = sspec["records"][fspec["record"]]["fields"]
            else:
                continue
            req = [k for k, v in shape_fields.items() if not v.get("optional")]
            opt = [k for k, v in shape_fields.items() if v.get("optional")]
            req_ref = "{}"
            opt_ref = "{}"
            if req:
                req_var = f"{prefix}_{fname}_req"
                lines.append(
                    f"inline constexpr std::array<std::string_view, {len(req)}> {req_var} = {{"
                    + ", ".join(cpp_str(k) for k in req)
                    + "};"
                )
                req_ref = req_var
            if opt:
                opt_var = f"{prefix}_{fname}_opt"
                lines.append(
                    f"inline constexpr std::array<std::string_view, {len(opt)}> {opt_var} = {{"
                    + ", ".join(cpp_str(k) for k in opt)
                    + "};"
                )
                opt_ref = opt_var
            shape_entries.append((fname, req_ref, opt_ref))

        if shape_entries:
            lines.append(
                f"inline constexpr std::array<ShapeSpec, {len(shape_entries)}> {prefix}_shapes = {{{{"
            )
            for fname, req_ref, opt_ref in shape_entries:
                lines.append(f"    {{{cpp_str(fname)}, {req_ref}, {opt_ref}}},")
            lines.append("}};")

        holds_ref = f"{prefix}_holds" if holds else "{}"
        shapes_ref = f"{prefix}_shapes" if shape_entries else "{}"
        table_var = f"k{pascal_case(sname)}"
        lines.append(
            f"inline constexpr ServiceTable {table_var} = {{"
            f"{cpp_str(sname)}, {prefix}_fields, {holds_ref}, {shapes_ref}}};"
        )
        lines.append("")
        all_table_refs.append(f"&{table_var}")

    lines.append(
        f"inline constexpr std::array<const ServiceTable*, {len(all_table_refs)}> kAll = {{"
        + ", ".join(all_table_refs)
        + "};"
    )
    lines.append("")
    lines.append("} // namespace tables")
    lines.append("")
    lines.append("} // namespace lunebar::contract::services")
    lines.append("")
    return "\n".join(lines)
