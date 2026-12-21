// Widget trees for the tests that build widgets: a widget built into a bar or on its own, read back
// through `host.inspect`. It loads the widget modules, so a test imports it after `needs_display()`:
// `const { on_bar, texts } = await import('./tree.js');`.

import { host } from 'lunebar:/lunebar/core/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { bar_specs, build_content } from 'lunebar:/lunebar/runtime/bars.js';
import { build, Mount } from 'lunebar:/lunebar/widgets/runtime/mount.js';
import { assert_eq, settle } from './harness.js';

/**
 * @typedef {import('lunebar:/lunebar/generated/host_functions.js').Inspected} Tree
 *
 * @typedef {import('lunebar:/lunebar/widgets/runtime/blueprint.js').Blueprint} Blueprint
 */

/** The output the bars are built for. */
export const output = { connector: 'DP-1', make: '', model: '', description: '' };

/**
 * `widget` built into a bar on `output`: the bar's centre section's first widget, as a tree, re-read
 * on each call.
 *
 * @param {Blueprint} widget
 */
export function on_bar(widget) {
    const [spec] = bar_specs({ main: { center: [widget] } });
    const { widget: content } = build_content(spec, output);
    return () => host.inspect(content.id).children[1].children[0];
}

/**
 * Builds what `make` returns on its own, as a dropdown builds its content: its tree, re-read on each
 * call, and what disposes it.
 *
 * @param {() => unknown} make
 */
export function opened(make) {
    const owner = new Owner(current_owner());
    const content = /** @type {Blueprint} a dropdown's content */ (owner.run(make));
    const widget = build(content, new Mount({ output, bar: 'main', owner }));
    return {
        tree: () => host.inspect(widget.id),
        dispose: () => owner.dispose(),
    };
}

/**
 * Builds what `make` returns, then frees it, checking it left no host handle (widget, timer,
 * subscription) behind.
 *
 * @param {() => unknown} make
 */
export async function assert_frees(make) {
    await settle();
    const before = host.handle_counts();
    opened(make).dispose();
    await settle();
    host.gc();
    assert_eq(host.handle_counts(), before, 'live handles after freeing');
}

/**
 * The text of every shown, non-empty label under `t`, in order.
 *
 * @param {Tree} t
 * @returns {string[]}
 */
export const texts = (t) =>
    t.visible ? [...(t.text ? [t.text] : []), ...t.children.flatMap(texts)] : [];

/**
 * The text of every non-empty label under `t`, shown or not.
 *
 * @param {Tree} t
 * @returns {string[]}
 */
export const all_texts = (t) => [...(t.text ? [t.text] : []), ...t.children.flatMap(all_texts)];

/**
 * @param {Tree} t
 * @param {string} c
 */
export const has = (t, c) => t.classes.includes(c);

/**
 * `t` and every node under it with class `c`.
 *
 * @param {Tree} t
 * @param {string} c
 * @returns {Tree[]}
 */
export const with_class = (t, c) => [
    ...(has(t, c) ? [t] : []),
    ...t.children.flatMap((x) => with_class(x, c)),
];
