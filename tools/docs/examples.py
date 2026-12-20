#!/usr/bin/env python3
"""Fill the pages' example blocks from tools/docs/shots/examples/: the source and its screenshots.

A page holds `<!-- example: name "alt text" -->` and `<!-- /example -->`; what is between them is
rewritten as a figure with the example's source (so the code shown is the code that was
photographed) and its light and dark screenshots from docs/shots/, which tools/docs/shots.sh takes.
A block whose example, header line (`// shot: bar`, `dropdown <name>`, `panel`, or `none` for code
that isn't photographed) or screenshots
don't exist is an error. Blocks don't nest.

Usage: tools/docs/examples.py   (run from the repo root; docs/*.html)
"""

import html
import pathlib
import re
import sys

BLOCK = re.compile(r'<!-- example: (\w+)(?: "([^"]*)")? -->.*?<!-- /example -->', re.S)
HEADER = re.compile(r'^// shot: (?:bar|panel|none|dropdown \w+)\n\n?')


def problem(name: str, root: pathlib.Path) -> str | None:
    """Why `name` can't be shown, or None."""
    path = root / "tools/docs/shots/examples" / f"{name}.js"
    if not path.exists():
        return f"no example {name}"
    if not HEADER.match(path.read_text()):
        return f"{path.name}: the first line must be '// shot: bar', 'dropdown <name>', 'panel' or 'none'"
    if path.read_text().startswith("// shot: none"):
        return None
    absent = [f"{name}-{scheme}.png" for scheme in ("light", "dark") if not (root / "docs/shots" / f"{name}-{scheme}.png").exists()]
    return f"{name}: no screenshot {', '.join(absent)} (tools/docs/shots.sh)" if absent else None


def figure(name: str, alt: str, root: pathlib.Path) -> str:
    source = (root / "tools/docs/shots/examples" / f"{name}.js").read_text()
    code = html.escape(HEADER.sub("", source).rstrip("\n"), quote=False)
    if source.startswith("// shot: none"):
        return (
            f'<!-- example: {name} "{alt}" -->\n'
            f'<figure class="example">\n<pre><code>{code}</code></pre>\n</figure>\n<!-- /example -->'
        )
    return (
        f'<!-- example: {name} "{alt}" -->\n'
        f'<figure class="example">\n<pre><code>{code}</code></pre>\n'
        f'<picture><source media="(prefers-color-scheme: dark)" srcset="shots/{name}-dark.png">'
        f'<img src="shots/{name}-light.png" alt="{html.escape(alt)}" loading="lazy"></picture>\n'
        f"</figure>\n<!-- /example -->"
    )


def main(root: pathlib.Path = pathlib.Path(__file__).resolve().parents[2]) -> int:
    missing = []
    for page in sorted((root / "docs").glob("*.html")):
        text = page.read_text()

        def fill(match: re.Match) -> str:
            name, alt = match.group(1), match.group(2) or match.group(1)
            why = problem(name, root)
            if why:
                missing.append(f"{page.name}: {why}")
                return match.group(0)
            return figure(name, alt, root)

        new = BLOCK.sub(fill, text)
        opened, matched = text.count("<!-- example:"), len(BLOCK.findall(text))
        if opened != matched:
            missing.append(f"{page.name}: {opened - matched} example marker(s) don't parse (a double quote in the alt text?)")
        if new != text:
            page.write_text(new)
    for line in missing:
        print(line, file=sys.stderr)
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
