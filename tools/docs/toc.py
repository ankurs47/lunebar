#!/usr/bin/env python3
"""Regenerate each page's "On this page" sidebar TOC from its main-content headings.

The TOC is an accordion: every `h2` is a topic, its `h3`s are its subtopics. Headings without an
`id` get one (slugified), so the generator owns the anchors. Run after editing the pages'
headings; the files are plain HTML, checked in.

Usage: tools/docs/toc.py [page.html ...]   (no args: every docs/*.html)
"""

import pathlib
import re
import sys

HEADING = re.compile(r'<h([23])([^>]*)>(.*?)</h\1>', re.S)
ID = re.compile(r'id="([^"]+)"')
TOC = re.compile(r'<nav class="toc" aria-label="On this page">.*?</nav>\n', re.S)
SCRIPT = re.compile(r'<script src="site\.js"[^>]*></script>')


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


def build_toc(headings):
    lines = ['<nav class="toc" aria-label="On this page">', '<h2>On this page</h2>', '<ul>']
    i = 0
    while i < len(headings):
        level, ident, text = headings[i]
        subs = []
        j = i + 1
        while j < len(headings) and headings[j][0] == '3':
            subs.append(headings[j])
            j += 1
        lines.append(f'<li class="toc-entry">')
        lines.append('<div class="toc-row">')
        lines.append(f'<a class="toc-link" href="#{ident}">{text}</a>')
        if subs:
            lines.append(f'<button class="toc-toggle" aria-expanded="false" '
                         f'aria-label="Show the sections of {re.sub("<[^>]+>", "", text)}"></button>')
        lines.append('</div>')
        if subs:
            lines.append('<ul class="toc-sub" hidden>')
            for _, sid, stext in subs:
                lines.append(f'<li><a href="#{sid}">{stext}</a></li>')
            lines.append('</ul>')
        lines.append('</li>')
        i = j
    lines.append('</ul>')
    lines.append('</nav>')
    return '\n'.join(lines)


def process(path: pathlib.Path) -> bool:
    text = path.read_text()
    main = re.search(r'<main>(.*?)</main>', text, re.S)
    if not main:
        print(f"{path.name}: no <main>, skipped")
        return False
    new_main, headings = parse_headings(main.group(1))
    text = text.replace(main.group(0), f'<main>{new_main}</main>')
    toc = build_toc(headings)
    if TOC.search(text):
        text = TOC.sub(toc + '\n', text)
    else:
        text = re.sub(r'(</aside>\n<div class="content">)',
                      f'{toc}\n\\1', text, count=1)
    if not SCRIPT.search(text):
        text = text.replace('</body>', '<script src="site.js" defer></script>\n</body>')
    path.write_text(text)
    return True


def main() -> None:
    paths = ([pathlib.Path(p) for p in sys.argv[1:]]
             if len(sys.argv) > 1 else sorted(pathlib.Path('docs').glob('*.html')))
    changed = sum(process(p) for p in paths)
    print(f"toc: {changed} page(s) rewritten")


if __name__ == '__main__':
    main()
