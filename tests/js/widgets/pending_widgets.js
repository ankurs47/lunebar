// Pending in widgets (api.md, "Pending"): a binding to a pending signal applies the prop's empty
// value; w.show, w.match and w.each show nothing. Needs a display, so it skips (exit 77) without
// one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { build, Mount } from 'lunebar:/lunebar/widgets/runtime/mount.js';
import { state, w } from 'lunebar';
import { assert_eq, needs_display, run, settle, test } from '../harness.js';

needs_display();

/** @typedef {import('lunebar:/lunebar/generated/host_functions.js').Inspected} Tree */

/**
 * `child` built in a column under an owner freed with the test's; returns the column's tree,
 * re-read on each call.
 *
 * @param {any} child
 */
function mount(child) {
    const owner = new Owner(current_owner());
    const column = build(child, new Mount({ owner }));
    return () => host.inspect(column.id);
}

/** @param {Tree} t @returns {string[]} */
const texts = (t) => (t.visible ? [...(t.text ? [t.text] : []), ...t.children.flatMap(texts)] : []);

test('a label of a pending signal is empty, then the value', async () => {
    const s = state();
    const tree = mount(w.label(s));
    assert_eq(texts(tree()), []);
    s.set('up');
    await settle();
    assert_eq(texts(tree()), ['up']);
});

test('w.show and w.match show neither branch nor fallback while pending', async () => {
    const when = state();
    const which = state();
    const tree = mount(w.row([w.show(when, 'yes', 'no'), w.match(which, { a: 'A' }, 'other')]));
    assert_eq(texts(tree()), []);
    when.set(false);
    which.set('a');
    await settle();
    assert_eq(texts(tree()), ['no', 'A']);
});

test('w.each of a pending list has no rows', async () => {
    const items = state();
    const key = (/** @type {string} */ i) => i;
    const tree = mount(w.row([w.each(items, (/** @type {string} */ i) => w.label(i), { key })]));
    assert_eq(texts(tree()), []);
    items.set(['a', 'b']);
    await settle();
    assert_eq(texts(tree()), ['a', 'b']);
});

test('a class toggled by a pending signal is off', async () => {
    const on = state();
    const tree = mount(w.label('x', { class: { lit: on } }));
    assert_eq(tree().classes.includes('lit'), false);
    on.set(true);
    await settle();
    assert_eq(tree().classes.includes('lit'), true);
});

await run();
