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

FUNCTION, VARIABLE, NAMESPACE, CLASS, INTERFACE, ALIAS = 64, 32, 4, 128, 256, 2097152
CONSTRUCTOR, PROPERTY, METHOD, ACCESSOR = 512, 1024, 2048, 262144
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
    kind = t["type"]
    if kind in ("intrinsic", "reference", "unknown"):
        name = t.get("name", "unknown")
        args = t.get("typeArguments")
        return name + (f"<{', '.join(type_text(a, depth) for a in args)}>" if args else "")
    if kind == "literal":
        value = t["value"]
        return "'" + value + "'" if isinstance(value, str) else json.dumps(value)
    if kind == "union":
        return " | ".join(type_text(a, depth) for a in t["types"])
    if kind == "intersection":
        return " & ".join(type_text(a, depth) for a in t["types"])
    if kind == "array":
        inner = type_text(t["elementType"], depth)
        return f"({inner})[]" if " " in inner and not inner.startswith("{") else f"{inner}[]"
    if kind == "tuple":
        return f"[{', '.join(type_text(a, depth) for a in t.get('elements', []))}]"
    if kind == "optional":
        return type_text(t["elementType"], depth) + "?"
    if kind == "query":
        return "typeof " + type_text(t["queryType"], depth)
    if kind == "indexedAccess":
        return f"{type_text(t['objectType'], depth)}[{type_text(t['indexType'], depth)}]"
    if kind == "typeOperator":
        return f"{t['operator']} {type_text(t['target'], depth)}"
    if kind == "predicate":
        return f"{t['name']} is {type_text(t.get('targetType'), depth)}"
    if kind == "reflection":
        return reflection_text(t["declaration"], depth)
    return "unknown"


def reflection_text(decl, depth: int) -> str:
    if decl.get("signatures"):
        return signature_text(decl["signatures"][0], arrow=True, depth=depth)
    members = decl.get("children", [])
    if depth > 1 or not members:
        return "{ ... }"
    fields = "; ".join(
        f"{m['name']}{'?' if m.get('flags', {}).get('isOptional') else ''}: {type_text(m.get('type'), depth + 1)}"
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


def comment_html(comment) -> str:
    """A comment's summary as paragraphs; backticked text becomes <code>."""
    if not comment:
        return ""
    parts = []
    for piece in comment.get("summary", []):
        if piece["kind"] == "code":
            parts.append(f"<code>{esc(piece['text'].strip('`'))}</code>")
        else:
            parts.append(esc(piece["text"]))
    text = "".join(parts).strip()
    paragraphs = [p.replace("\n", " ") for p in re.split(r"\n\s*\n", text) if p.strip()]
    return "".join(f"<p>{p}</p>\n" for p in paragraphs)


def inline(comment) -> str:
    return comment_html(comment).replace("<p>", "").replace("</p>\n", " ").strip()


def tag_text(comment, tag: str) -> str:
    for block in (comment or {}).get("blockTags", []):
        if block["tag"] == tag:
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
    return "<table>\n<tr><th>Parameter</th><th>What it is</th></tr>\n" + "\n".join(rows) + "\n</table>\n"


def anchor(prefix: str, name: str) -> str:
    return re.sub(r"[^a-z0-9]+", "-", f"{prefix}-{name}".lower()).strip("-")


def heading(prefix: str, name: str, level: int) -> tuple[str, str]:
    shown = f"{prefix}.{name}" if prefix else name
    return shown, f'<h{level} id="{anchor(prefix, name)}"><code>{esc(shown)}</code></h{level}>\n'


def function_block(item, signatures, prefix: str, level: int) -> str:
    shown, body = heading(prefix, item["name"], level)
    for sig in signatures:
        body += f"<pre><code>{esc(signature_text(sig, name=shown))}</code></pre>\n"
        body += comment_html(sig.get("comment")) + params_table(sig) + tag_text(sig.get("comment"), "@returns")
    return body


def variable_block(item, prefix: str, level: int) -> str:
    shown, body = heading(prefix, item["name"], level)
    body += f"<pre><code>{esc(shown)}: {esc(type_text(item.get('type')))}</code></pre>\n"
    return body + comment_html(item.get("comment"))


def member_label(m) -> tuple[str, str] | None:
    if m["kind"] in (CONSTRUCTOR, METHOD) and m.get("signatures"):
        sig = m["signatures"][0]
        return signature_text(sig, name=m["name"] if m["kind"] == METHOD else "new"), inline(sig.get("comment"))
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
    return "<table>\n<tr><th>Member</th><th>What it is</th></tr>\n" + "\n".join(rows) + "\n</table>\n"


def type_block(item, prefix: str, level: int) -> str:
    shown, body = heading(prefix, item["name"], level)
    body += comment_html(item.get("comment"))
    declared = item.get("type")
    if item["kind"] == ALIAS and declared:
        decl = declared.get("declaration") if declared["type"] == "reflection" else None
        if decl and decl.get("children"):
            return body + member_rows(decl["children"])
        return body + f"<pre><code>type {esc(item['name'])} = {esc(type_text(declared))}</code></pre>\n"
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
    body = f'<h2 id="{anchor("ns", name)}"><code>{esc(name)}</code></h2>\n' + comment_html(item.get("comment"))
    children = sorted(item.get("children", []), key=lambda c: c["name"])
    return body + "".join(item_block(c, name, 3) for c in children)


def section(title: str, items) -> str:
    body = f'<h2 id="{anchor("sec", title)}">{title}</h2>\n'
    return body + "".join(item_block(i, "", 3) for i in sorted(items, key=lambda i: i["name"]))


def build_main(project) -> str:
    children = project["children"]
    parts = [
        "<h1>API reference</h1>\n",
        '<p class="lead">Every export of <code>import ... from \'lunebar\'</code>, generated from the '
        'JSDoc on the code by <code>tools/docs/reference.sh</code>. The <a href="api.html">API</a> page '
        "teaches the model; this page lists what exists, with exact signatures. Widgets are on "
        '<a href="widgets.html">Widgets</a> and <a href="builtins.html">Built-ins</a>, services on '
        '<a href="services.html">Services</a>.</p>\n',
    ]
    for title, kinds in SECTIONS:
        items = [c for c in children if c["kind"] in kinds]
        if items:
            parts.append(section(title, items))
    parts += [namespace_section(c) for c in sorted(children, key=lambda c: c["name"]) if c["kind"] == NAMESPACE]
    return "\n".join(parts)


def main() -> None:
    project = json.loads(pathlib.Path(sys.argv[1]).read_text())
    page = pathlib.Path(sys.argv[2])
    text = page.read_text()
    main_html = f"<main>\n{build_main(project)}\n</main>"
    page.write_text(re.sub(r"<main>.*?</main>", lambda _: main_html, text, flags=re.S))


if __name__ == "__main__":
    main()
