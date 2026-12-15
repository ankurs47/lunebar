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
