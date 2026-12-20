#!/usr/bin/env python3
"""Regenerate each page's sidebar: one navigation tree.

The tree holds the site's pages in collapsible groups (accordion, one open at a time) and, under
the current page's link, that page's own sections (its `h2` topics, each expanding to its `h3`
subtopics). Headings without an `id` get one (slugified), so the generator owns the anchors.
The expand/collapse behaviour is site.js. Run after editing the pages' headings; the files are
plain HTML, checked in.

Usage: tools/docs/toc.py [page.html ...]   (no args: every docs/*.html; run from the repo root)
"""

import pathlib
import re
import sys

HEADING = re.compile(r'<h([23])([^>]*)>(.*?)</h\1>', re.S)
ID = re.compile(r'id="([^"]+)"')
ASIDE = re.compile(r'<aside class="sidebar">.*?</aside>', re.S)
SCRIPT = re.compile(r'<script src="site\.js"[^>]*></script>')
INDEX = re.compile(r'<script src="search-index\.js"[^>]*></script>')

NAV_GROUPS = [
    ("Getting started", ["installation.html", "config.html"]),
    ("Guides", ["tutorial.html", "companion.html"]),
    ("Reference", [
        "api.html", "reference.html", "widgets.html", "builtins.html", "services.html", "theming.html",
        "dropdowns.html", "icons.html", "ipc.html", "diagnostics.html",
    ]),
    ("Development", ["development.html"]),
]

NAV_NAMES = {
    "index.html": "Home",
    "installation.html": "Installation",
    "config.html": "Configuration",
    "api.html": "API",
    "reference.html": "API reference",
    "tutorial.html": "Write a widget",
    "companion.html": "Companion programs",
    "widgets.html": "Widgets",
    "builtins.html": "Built-ins",
    "services.html": "Services",
    "theming.html": "Theming",
    "dropdowns.html": "Dropdowns",
    "icons.html": "Icons",
    "ipc.html": "CLI &amp; IPC",
    "diagnostics.html": "Diagnostics",
    "development.html": "Development",
}


def slug(text: str) -> str:
    text = re.sub(r'<[^>]+>', '', text)  # strip inline code/markup
    text = text.lower()
    text = re.sub(r'[^a-z0-9]+', '-', text)
    return text.strip('-')


def parse_headings(main: str):
    """[(level, id, text)] for h2/h3 in `main`, ids added where missing."""
    out = []
    used = set()

    def repl(match):
        level, attrs, inner = match.group(1), match.group(2), match.group(3).strip()
        found = ID.search(attrs)
        if found:
            ident = found.group(1)
        else:
            base = slug(inner)
            ident = base
            n = 2
            while ident in used:
                ident = f"{base}-{n}"
                n += 1
        used.add(ident)
        out.append((level, ident, inner))
        if found:
            return match.group(0)
        return f'<h{level} id="{ident}"{attrs}>{inner}</h{level}>'

    return re.sub(r'<h([23])([^>]*)>(.*?)</h\1>', repl, main, flags=re.S), out


def tree_link(page: str, current: str, *, indent: int = 1) -> str:
    classes = 'tree-link' + (' active' if page == current else '')
    pad = '  ' * indent
    return f'{pad}<a class="{classes}" href="{page}">{NAV_NAMES[page]}</a>'


def tree_sections(headings, indent: int = 2):
    """The current page's topics, each expanding in place to its subtopics."""
    pad = '  ' * indent
    lines = [f'{pad}<div class="tree-sections">']
    i = 0
    while i < len(headings):
        _, ident, text = headings[i]
        subs = []
        j = i + 1
        while j < len(headings) and headings[j][0] == '3':
            subs.append(headings[j])
            j += 1
        if subs:
            lines.append(f'{pad}  <div class="tree-section">')
            lines.append(f'{pad}    <div class="tree-row">')
            lines.append(f'{pad}      <a class="tree-link sub" href="#{ident}">{text}</a>')
            label = re.sub(r'<[^>]+>', '', text)
            lines.append(f'{pad}      <button class="tree-chevron" aria-expanded="false" '
                         f'aria-label="Show the sections of {label}"></button>')
            lines.append(f'{pad}    </div>')
            lines.append(f'{pad}    <div class="tree-branch">')
            for _, sid, stext in subs:
                lines.append(f'{pad}      <a class="tree-link sub2" href="#{sid}">{stext}</a>')
            lines.append(f'{pad}    </div>')
            lines.append(f'{pad}  </div>')
        else:
            lines.append(f'{pad}  <a class="tree-link sub" href="#{ident}">{text}</a>')
        i = j
    lines.append(f'{pad}</div>')
    return '\n'.join(lines)


def strip_tags(text: str) -> str:
    text = re.sub(r'<[^>]+>', ' ', text)
    return re.sub(r'\s+', ' ', text).strip()


def page_search_entries(main: str):
    """[(anchor, title, snippet)] per h2/h3: the section's body as the snippet."""
    parts = list(re.finditer(r'<h([23])([^>]*)>(.*?)</h\1>', main, re.S))
    entries = []
    for i, m in enumerate(parts):
        attrs = m.group(2)
        ident = ID.search(attrs)
        if not ident:
            continue
        end = parts[i + 1].start() if i + 1 < len(parts) else len(main)
        body = strip_tags(main[m.end():end])
        if len(body) > 320:
            body = body[:body.rfind(' ', 0, 320)]
        entries.append((ident.group(1), strip_tags(m.group(3)), body))
    return entries


def build_sidebar(current: str, headings) -> str:
    lines = [
        '<aside class="sidebar">',
        '<div class="brand">',
        '<span class="brand-mark">L</span>',
        '<a class="site-title" href="index.html">Lunebar</a>',
        '</div>',
        '<div class="search">',
        '<input id="search" type="search" placeholder="Search the docs" autocomplete="off"',
        '       spellcheck="false" aria-label="Search the docs">',
        '<span class="search-key">/</span>',
        '</div>',
        '<div id="search-results" class="search-results" hidden></div>',
        '<nav class="tree">',
    ]
    if current == 'index.html':
        lines.append(tree_link('index.html', current))
    else:
        lines.append(tree_link('index.html', current))
    for group, pages in NAV_GROUPS:
        open_group = current in pages
        lines.append(f'<div class="tree-group{" open" if open_group else ""}">')
        lines.append(f'<button class="tree-toggle" aria-expanded="'
                     f'{"true" if open_group else "false"}">{group}</button>')
        lines.append(f'<div class="tree-branch{" open" if open_group else ""}">')
        for page in pages:
            lines.append(tree_link(page, current))
            if page == current:
                lines.append(tree_sections(headings))
        lines.append('</div>')
        lines.append('</div>')
    lines.append('</nav>')
    lines.append('</aside>')
    return '\n'.join(lines)


def process(path: pathlib.Path) -> bool:
    text = path.read_text()
    main = re.search(r'<main>(.*?)</main>', text, re.S)
    if not main:
        print(f"{path.name}: no <main>, skipped")
        return False
    new_main, headings = parse_headings(main.group(1))
    text = text.replace(main.group(0), f'<main>{new_main}</main>')
    sidebar = build_sidebar(path.name, headings)
    if ASIDE.search(text):
        text = ASIDE.sub(sidebar, text)
    else:
        print(f"{path.name}: no sidebar, skipped")
        return False
    if not SCRIPT.search(text):
        text = text.replace('</body>', '<script src="site.js" defer></script>\n</body>')
    if not INDEX.search(text):
        text = text.replace('<script src="site.js" defer></script>',
                            '<script src="search-index.js" defer></script>\n'
                            '<script src="site.js" defer></script>')
    path.write_text(text)
    return True


def build_index_file(pages: list[pathlib.Path]) -> None:
    """docs/search-index.js: every page, its sections, and a snippet for each."""
    import json

    entries = []
    for path in pages:
        text = path.read_text()
        title = re.search(r'<title>(.*?)</title>', text)
        h1 = re.search(r'<h1[^>]*>(.*?)</h1>', text, re.S)
        lead = re.search(r'<p class="lead">(.*?)</p>', text, re.S)
        main = re.search(r'<main>(.*?)</main>', text, re.S)
        if not main:
            continue
        name = strip_tags(h1.group(1)) if h1 else (strip_tags(title.group(1)) if title else path.stem)
        entries.append({
            'p': name.replace('— Lunebar', '').strip(),
            'u': path.name,
            'a': '',
            't': name.replace('— Lunebar', '').strip(),
            's': strip_tags(lead.group(1)) if lead else '',
        })
        for anchor, sec_title, snippet in page_search_entries(main.group(1)):
            entries.append({
                'p': name.replace('— Lunebar', '').strip(),
                'u': path.name,
                'a': anchor,
                't': sec_title,
                's': snippet,
            })
    out = pathlib.Path('docs/search-index.js')
    out.write_text('// Generated by tools/docs/toc.py; the search index (site.js reads it).\n'
                   'window.LUNEBAR_SEARCH = ' + json.dumps(entries, ensure_ascii=False) + ';\n')
    print(f"toc: {len(entries)} search entries written")


def main() -> None:
    paths = ([pathlib.Path(p) for p in sys.argv[1:]]
             if len(sys.argv) > 1 else sorted(pathlib.Path('docs').glob('*.html')))
    changed = sum(process(p) for p in paths)
    print(f"toc: {changed} page(s) rewritten")
    if len(sys.argv) == 1:
        build_index_file(paths)


if __name__ == '__main__':
    main()
