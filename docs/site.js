// The sidebar's "On this page": an accordion of the page's topics. Clicking a topic expands it in
// place to show its subtopics, and closes the previously expanded one. A topic without subtopics
// is a plain link.

/** @param {Element} sub */
function close(sub) {
    sub.hidden = true;
    const entry = sub.closest('.toc-entry');
    entry?.querySelector('.toc-toggle')?.setAttribute('aria-expanded', 'false');
}

/** @param {Element} entry */
function expand(entry) {
    const sub = entry.querySelector('.toc-sub');
    if (!sub) return;
    document.querySelectorAll('.toc-sub').forEach(close);
    sub.hidden = false;
    entry.querySelector('.toc-toggle')?.setAttribute('aria-expanded', 'true');
}

for (const toggle of document.querySelectorAll('.toc-toggle')) {
    toggle.addEventListener('click', () => {
        const entry = /** @type {Element} */ (toggle.closest('.toc-entry'));
        const sub = entry.querySelector('.toc-sub');
        if (!sub) return;
        if (sub.hidden) expand(entry);
        else close(sub);
    });
}

for (const link of document.querySelectorAll('.toc-link')) {
    link.addEventListener('click', () => {
        const entry = link.closest('.toc-entry');
        if (entry?.querySelector('.toc-sub')) expand(entry);
    });
}
