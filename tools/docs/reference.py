#!/usr/bin/env python3
"""Regenerate docs/reference.html's <main> from TypeDoc's JSON of js/lunebar/index.js.

The reference is the JSDoc on the public exports (what `import ... from 'lunebar'` reaches), so
it cannot drift from the code; the prose pages teach, this page lists. Run through
tools/docs/reference.sh, which runs TypeDoc, this, then toc.py for the sidebar.

Usage: tools/docs/reference.py typedoc.json docs/reference.html
"""

import html
import json
import pathlib
import re
import sys

FUNCTION, VARIABLE, NAMESPACE, CLASS = 64, 32, 4, 128
INTERFACE, ALIAS, REFERENCE = 256, 2097152, 4194304
CONSTRUCTOR, PROPERTY, METHOD, ACCESSOR = 512, 1024, 2048, 262144
ANCHORED: set[str] = set()  # top-level names with an entry, filled by build_main
SECTIONS = [
    ("Functions", {FUNCTION}),
    ("Values", {VARIABLE}),
    ("Classes", {CLASS}),
    ("Types", {INTERFACE, ALIAS}),
]


def esc(text: str) -> str:
    return html.escape(text, quote=False)


def type_text(t, depth: int = 0) -> str:
    """A TypeDoc type as TypeScript source, short enough for a signature line."""
    if t is None:
        return "unknown"
    handler = TYPE_TEXT.get(t["type"], lambda _t, _d: "unknown")
    return handler(t, depth)


def named_text(t, depth: int) -> str:
    args = t.get("typeArguments")
    name = t.get("name", "unknown")
    return name + (f"<{', '.join(type_text(a, depth) for a in args)}>" if args else "")


def literal_text(t, _depth: int) -> str:
    value = t["value"]
    return "'" + value + "'" if isinstance(value, str) else json.dumps(value)


def array_text(t, depth: int) -> str:
    inner = type_text(t["elementType"], depth)
    return f"({inner})[]" if " " in inner and not inner.startswith("{") else f"{inner}[]"


def joined(separator: str):
    return lambda t, depth: separator.join(type_text(a, depth) for a in t["types"])


TYPE_TEXT = {
    "intrinsic": named_text,
    "reference": named_text,
    "unknown": named_text,
    "literal": literal_text,
    "union": joined(" | "),
    "intersection": joined(" & "),
    "array": array_text,
    "tuple": lambda t, d: f"[{', '.join(type_text(a, d) for a in t.get('elements', []))}]",
    "optional": lambda t, d: type_text(t["elementType"], d) + "?",
    "query": lambda t, d: "typeof " + type_text(t["queryType"], d),
    "indexedAccess": lambda t, d: (
        f"{type_text(t['objectType'], d)}[{type_text(t['indexType'], d)}]"
    ),
    "typeOperator": lambda t, d: f"{t['operator']} {type_text(t['target'], d)}",
    "predicate": lambda t, d: f"{t['name']} is {type_text(t.get('targetType'), d)}",
    "reflection": lambda t, d: reflection_text(t["declaration"], d),
}


def reflection_text(decl, depth: int) -> str:
    if decl.get("signatures"):
        return signature_text(decl["signatures"][0], arrow=True, depth=depth)
    members = decl.get("children", [])
    if depth > 1 or not members:
        return "{ ... }"
    fields = "; ".join(
        f"{m['name']}{'?' if m.get('flags', {}).get('isOptional') else ''}: "
        f"{type_text(m.get('type'), depth + 1)}"
        for m in members
    )
    return "{ " + fields + " }"


def parameters_text(sig, depth: int) -> str:
    out = []
    for p in sig.get("parameters", []):
        rest = "..." if p.get("flags", {}).get("isRest") else ""
        opt = "?" if p.get("flags", {}).get("isOptional") else ""
        out.append(f"{rest}{p['name']}{opt}: {type_text(p.get('type'), depth + 1)}")
    return ", ".join(out)


def signature_text(sig, *, arrow: bool = False, depth: int = 0, name: str = "") -> str:
    generics = sig.get("typeParameters")
    head = f"<{', '.join(g['name'] for g in generics)}>" if generics else ""
    params = parameters_text(sig, depth)
    ret = type_text(sig.get("type"), depth + 1)
    if arrow:
        return f"{head}({params}) => {ret}"
    return f"{name}{head}({params}): {ret}"


def link_html(text: str) -> str:
    """A {@link Name} as a link to Name's entry when the page has one, else as code."""
    name = re.split(r"[\s|]", text.strip(), maxsplit=1)[0]
    if name in ANCHORED:
        return f'<a href="#{anchor("", name)}"><code>{esc(name)}</code></a>'
    return f"<code>{esc(name)}</code>"


def comment_html(comment) -> str:
    """A comment's summary as paragraphs; backticked text becomes <code>."""
    if not comment:
        return ""
    parts = []
    for piece in comment.get("summary", []):
        if piece["kind"] == "code":
            parts.append(f"<code>{esc(piece['text'].strip('`'))}</code>")
        elif piece["kind"] == "inline-tag" and piece.get("tag") == "@link":
            parts.append(link_html(piece["text"]))
        else:
            parts.append(esc(piece["text"]))
    text = "".join(parts).strip()
    paragraphs = [p.replace("\n", " ") for p in re.split(r"\n\s*\n", text) if p.strip()]
    return "".join(f"<p>{p}</p>\n" for p in paragraphs)


def inline(comment) -> str:
    return comment_html(comment).replace("<p>", "").replace("</p>\n", " ").strip()


def returns_text(comment) -> str:
    for block in (comment or {}).get("blockTags", []):
        if block["tag"] == "@returns":
            text = inline({"summary": block["content"]})
            return f"<p><strong>Returns</strong> {text}</p>\n" if text else ""
    return ""


def params_table(sig) -> str:
    rows = [
        f"<tr><td><code>{esc(p['name'])}</code></td><td>{inline(p.get('comment'))}</td></tr>"
        for p in sig.get("parameters", [])
        if p.get("comment")
    ]
    if not rows:
        return ""
    head = "<table>\n<tr><th>Parameter</th><th>What it is</th></tr>\n"
    return head + "\n".join(rows) + "\n</table>\n"


def anchor(prefix: str, name: str) -> str:
    return re.sub(r"[^a-z0-9]+", "-", f"{prefix}-{name}".lower()).strip("-")


def heading(prefix: str, name: str, level: int) -> tuple[str, str]:
    shown = f"{prefix}.{name}" if prefix else name
    return shown, f'<h{level} id="{anchor(prefix, name)}"><code>{esc(shown)}</code></h{level}>\n'


def function_block(item, signatures, prefix: str, level: int) -> str:
    shown, body = heading(prefix, item["name"], level)
    for sig in signatures:
        body += f"<pre><code>{esc(signature_text(sig, name=shown))}</code></pre>\n"
        comment = sig.get("comment")
        body += comment_html(comment) + params_table(sig) + returns_text(comment)
    return body


def variable_block(item, prefix: str, level: int) -> str:
    shown, body = heading(prefix, item["name"], level)
    body += f"<pre><code>{esc(shown)}: {esc(type_text(item.get('type')))}</code></pre>\n"
    return body + comment_html(item.get("comment"))


def member_label(m) -> tuple[str, str] | None:
    if m["kind"] in (CONSTRUCTOR, METHOD) and m.get("signatures"):
        sig = m["signatures"][0]
        name = m["name"] if m["kind"] == METHOD else "new"
        return signature_text(sig, name=name), inline(sig.get("comment"))
    if m["kind"] in (PROPERTY, ACCESSOR, VARIABLE):
        getter = m.get("getSignature") or {}
        opt = "?" if m.get("flags", {}).get("isOptional") else ""
        label = f"{m['name']}{opt}: {type_text(m.get('type') or getter.get('type'))}"
        return label, inline(m.get("comment") or getter.get("comment"))
    return None


def member_rows(children) -> str:
    rows = []
    for m in children:
        labelled = member_label(m)
        if labelled:
            rows.append(f"<tr><td><code>{esc(labelled[0])}</code></td><td>{labelled[1]}</td></tr>")
    if not rows:
        return ""
    head = "<table>\n<tr><th>Member</th><th>What it is</th></tr>\n"
    return head + "\n".join(rows) + "\n</table>\n"


def type_block(item, prefix: str, level: int) -> str:
    shown, body = heading(prefix, item["name"], level)
    body += comment_html(item.get("comment"))
    declared = item.get("type")
    if item["kind"] == ALIAS and declared:
        decl = declared.get("declaration") if declared["type"] == "reflection" else None
        if decl and decl.get("children"):
            return body + member_rows(decl["children"])
        alias = f"type {item['name']} = {type_text(declared)}"
        return body + f"<pre><code>{esc(alias)}</code></pre>\n"
    return body + member_rows(item.get("children", []))


def item_block(item, prefix: str, level: int) -> str:
    kind = item["kind"]
    if kind == FUNCTION:
        return function_block(item, item.get("signatures", []), prefix, level)
    if kind == VARIABLE:
        t = item.get("type") or {}
        if t.get("type") == "reflection" and t["declaration"].get("signatures"):
            return function_block(item, t["declaration"]["signatures"], prefix, level)
        return variable_block(item, prefix, level)
    return type_block(item, prefix, level)


def namespace_section(item) -> str:
    name = item["name"]
    heading = f'<h2 id="{anchor("ns", name)}"><code>{esc(name)}</code></h2>\n'
    body = heading + comment_html(item.get("comment"))
    children = sorted(item.get("children", []), key=lambda c: c["name"])
    return body + "".join(item_block(c, name, 3) for c in children)


def section(title: str, items) -> str:
    body = f'<h2 id="{anchor("sec", title)}">{title}</h2>\n'
    return body + "".join(item_block(i, "", 3) for i in sorted(items, key=lambda i: i["name"]))


def build_main(project) -> str:
    children = project["children"]
    ANCHORED.update(c["name"] for c in children if c["kind"] != NAMESPACE)
    ANCHORED.update(
        f"{c['name']}.{m['name']}"
        for c in children
        if c["kind"] == NAMESPACE
        for m in c.get("children", [])
    )
    parts = [
        "<h1>API reference</h1>\n",
        '<p class="lead">Every export of <code>import ... from \'lunebar\'</code>, generated '
        'from the JSDoc on the code by <code>tools/docs/reference.sh</code>. The '
        '<a href="api.html">API</a> page '
        "teaches the model; this page lists what exists, with exact signatures. Widgets are on "
        '<a href="widgets.html">Widgets</a> and <a href="builtins.html">Built-ins</a>, services on '
        '<a href="services.html">Services</a>.</p>\n',
    ]
    for title, kinds in SECTIONS:
        items = [c for c in children if c["kind"] in kinds]
        if items:
            parts.append(section(title, items))
    spaces = [c for c in sorted(children, key=lambda c: c["name"]) if c["kind"] == NAMESPACE]
    parts += [namespace_section(c) for c in spaces]
    return "\n".join(parts)


def described(item) -> bool:
    """Whether an export says what it is: a summary on it, on a signature or on a function value."""
    declared = (item.get("type") or {}).get("declaration") or {}
    signatures = item.get("signatures") or declared.get("signatures") or []
    comments = [item.get("comment"), *[s.get("comment") for s in signatures]]
    return any(c and c.get("summary") for c in comments)


def undescribed(items, prefix: str = "") -> list[str]:
    """The public exports and namespace members with no description, by dotted name (`http.get`)."""
    missing = []
    for item in items:
        name = f"{prefix}{item['name']}"
        if item["kind"] == NAMESPACE:
            missing += undescribed(item.get("children", []), f"{name}.")
        elif item["kind"] != REFERENCE and not described(item):
            missing.append(name)
    return missing


def main() -> int:
    project = json.loads(pathlib.Path(sys.argv[1]).read_text())
    page = pathlib.Path(sys.argv[2])
    text = page.read_text()
    main_html = f"<main>\n{build_main(project)}\n</main>"
    page.write_text(re.sub(r"<main>.*?</main>", lambda _: main_html, text, flags=re.S))
    missing = undescribed(project["children"])
    if missing:
        print("exports with no JSDoc description (docs/reference.html needs one):", file=sys.stderr)
        print("  " + "\n  ".join(missing), file=sys.stderr)
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
