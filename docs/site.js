// The sidebar tree. Groups open one at a time; under the current page, each topic expands in
// place to its subtopics and the previously expanded one closes. Scrolling the page opens and
// highlights the section you're in.

/** @param {Element} el */
const open_group = (el) => {
    for (const g of document.querySelectorAll('.tree-group')) {
        g.classList.remove('open');
        g.querySelector(':scope > .tree-toggle')?.setAttribute('aria-expanded', 'false');
    }
    el.classList.add('open');
    el.querySelector(':scope > .tree-toggle')?.setAttribute('aria-expanded', 'true');
};

for (const toggle of document.querySelectorAll('.tree-toggle')) {
    toggle.addEventListener('click', () => {
        const group = /** @type {Element} */ (toggle.closest('.tree-group'));
        if (!group) return;
        if (group.classList.contains('open')) {
            group.classList.remove('open');
            toggle.setAttribute('aria-expanded', 'false');
        } else {
            open_group(group);
        }
    });
}

/** @param {Element} section */
const open_section = (section) => {
    for (const s of document.querySelectorAll('.tree-section.open')) {
        s.classList.remove('open');
        s.querySelector(':scope > .tree-row .tree-chevron')?.setAttribute('aria-expanded', 'false');
    }
    section.classList.add('open');
    section.querySelector(':scope > .tree-row .tree-chevron')?.setAttribute('aria-expanded', 'true');
};

for (const chevron of document.querySelectorAll('.tree-chevron')) {
    chevron.addEventListener('click', () => {
        const section = /** @type {Element} */ (chevron.closest('.tree-section'));
        if (!section) return;
        if (section.classList.contains('open')) {
            section.classList.remove('open');
            chevron.setAttribute('aria-expanded', 'false');
        } else {
            open_section(section);
        }
    });
}

// Clicking a topic link opens its section, then the anchor does its thing.
for (const link of document.querySelectorAll('.tree-section > .tree-row a')) {
    link.addEventListener('click', () => {
        const section = link.closest('.tree-section');
        if (section) open_section(section);
    });
}

// Scrollspy: highlight the section you're reading, expanding it as you pass it.
const headings = [...document.querySelectorAll('main h2[id], main h3[id]')];
const links = new Map(
    [...document.querySelectorAll('.tree-sections a[href^="#"]')].map((a) => [a.getAttribute('href').slice(1), a]),
);

/** The heading that's currently at the top of the viewport. */
function current_heading() {
    const probe = window.scrollY + 120;
    let found = headings[0];
    for (const h of headings) {
        if (h.getBoundingClientRect().top + window.scrollY <= probe) found = h;
        else break;
    }
    return found;
}

/** @param {string | null} id */
function highlight(id) {
    for (const a of links.values()) a.classList.remove('current');
    if (!id) return;
    const a = links.get(id);
    if (!a) return;
    a.classList.add('current');
    const section = a.closest('.tree-section');
    if (section) open_section(section);
}

let ticking = false;
function on_scroll() {
    if (ticking) return;
    ticking = true;
    requestAnimationFrame(() => {
        const h = current_heading();
        highlight(h?.id ?? null);
        ticking = false;
    });
}

window.addEventListener('scroll', on_scroll, { passive: true });
window.addEventListener('resize', on_scroll, { passive: true });
on_scroll();

/* Search: `/` or Ctrl/Cmd+K focuses the box; the results panel is a dropdown below it. */

const INDEX = window.LUNEBAR_SEARCH || [];
const input = /** @type {HTMLInputElement | null} */ (document.getElementById('search'));
const panel = /** @type {HTMLElement | null} */ (document.getElementById('search-results'));

/** @param {string} s */
const norm = (s) => s.toLowerCase();

/** @param {string} text */
const esc = (text) => text.replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));

/** The snippet around the first match, with the words marked. */
function snippet(entry, words) {
    const body = norm(entry.s);
    const title = norm(entry.t);
    let at = -1;
    let hit = '';
    for (const w of words) {
        const i = body.indexOf(w);
        if (i >= 0) { at = i; hit = w; break; }
    }
    if (at < 0) for (const w of words) {
        const i = title.indexOf(w);
        if (i >= 0) { at = 0; hit = w; break; }
    }
    const text = at >= 0 ? entry.s : '';
    const start = Math.max(0, at - 60);
    const cut = text.slice(start, start + 140);
    const shown = (start > 0 ? '…' : '') + cut + (start + 140 < text.length ? '…' : '');
    const re = new RegExp('(' + words.map((w) => w.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')).join('|') + ')', 'gi');
    return shown.replace(re, '<mark>$1</mark>');
}

function run_search() {
    const q = input.value.trim();
    if (!q || !panel) {
        panel.hidden = true;
        return;
    }
    const words = norm(q).split(/\s+/).filter(Boolean);
    const full = norm(q);
    const scored = [];
    for (const e of INDEX) {
        const t = norm(e.t);
        const b = norm(e.s);
        const p = norm(e.p);
        let score = 0;
        if (t.includes(full)) score += 60 + (t.startsWith(full) ? 40 : 0);
        else if (b.includes(full)) score += 30;
        let ok = true;
        for (const w of words) {
            const tw = t.includes(w) ? 14 : 0;
            const bw = b.includes(w) ? 5 : 0;
            const pw = p.includes(w) ? 1 : 0;
            if (!tw && !bw && !pw) { ok = false; break; }
            score += tw + bw + pw;
        }
        if (ok) scored.push({ e, score });
    }
    scored.sort((a, b) => b.score - a.score);
    panel.innerHTML = '';
    for (const { e } of scored.slice(0, 10)) {
        const a = document.createElement('a');
        a.className = 'search-result';
        a.href = `${e.u}${e.a ? '#' + e.a : ''}`;
        const head = document.createElement('div');
        head.className = 'search-result-head';
        head.textContent = e.a ? `${e.p} · ${e.t}` : e.p;
        const body = document.createElement('div');
        body.className = 'search-result-snippet';
        body.innerHTML = e.a ? snippet(e, words) : snippet(e, words);
        a.append(head, body);
        panel.append(a);
    }
    if (!scored.length) {
        const empty = document.createElement('div');
        empty.className = 'search-empty';
        empty.textContent = `No results for “${q}”`;
        panel.append(empty);
    }
    panel.hidden = false;
    panel.querySelectorAll('.search-result').forEach((el) => el.classList.remove('selected'));
    const first = panel.querySelector('.search-result');
    first?.classList.add('selected');
}

function place_panel() {
    if (!panel || !input) return;
    const rect = input.getBoundingClientRect();
    panel.style.position = 'fixed';
    panel.style.top = `${rect.bottom + 6}px`;
    panel.style.left = `${Math.min(rect.left, window.innerWidth - 430)}px`;
    panel.style.width = `${Math.min(420, window.innerWidth - 16)}px`;
}

function move_selection(delta) {
    if (!panel || panel.hidden) return;
    const items = [...panel.querySelectorAll('.search-result')];
    const i = items.findIndex((el) => el.classList.contains('selected'));
    items.forEach((el) => el.classList.remove('selected'));
    const next = items[(i + delta + items.length) % items.length];
    next?.classList.add('selected');
    next?.scrollIntoView({ block: 'nearest' });
}

if (input && panel) {
    input.addEventListener('input', () => { run_search(); place_panel(); });
    input.addEventListener('focus', () => { run_search(); place_panel(); });
    input.addEventListener('keydown', (e) => {
        if (e.key === 'ArrowDown') { e.preventDefault(); move_selection(1); }
        else if (e.key === 'ArrowUp') { e.preventDefault(); move_selection(-1); }
        else if (e.key === 'Enter') {
            e.preventDefault();
            const sel = panel.querySelector('.search-result.selected');
            if (sel) window.location.href = /** @type {HTMLAnchorElement} */ (sel).href;
        } else if (e.key === 'Escape') { panel.hidden = true; input.blur(); }
    });
    document.addEventListener('click', (e) => {
        if (!e.target || !(/** @type {Node} */ (e.target)).contains) return;
        if (e.target instanceof Node && !input.contains(e.target) && !panel.contains(e.target)) {
            panel.hidden = true;
        }
    });
    window.addEventListener('scroll', () => { if (!panel.hidden) place_panel(); }, { passive: true });
    document.addEventListener('keydown', (e) => {
        const typing = e.target instanceof HTMLElement && /^(INPUT|TEXTAREA|SELECT)$/.test(e.target.tagName);
        if ((e.key === '/' && !typing) || ((e.ctrlKey || e.metaKey) && e.key === 'k')) {
            e.preventDefault();
            input.focus();
            input.select();
            place_panel();
        }
    });
}
