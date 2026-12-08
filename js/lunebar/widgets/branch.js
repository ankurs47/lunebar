// `w.show` and `w.match` (widgets.md): a child chosen by a value, built only while it's chosen and
// disposed, with everything it made, when it isn't. They insert into the container they sit in.
// A branch is a child (a blueprint or text, which cost nothing until built) or a function, called
// with the value's fields as signals (`p => w.label(p.title)`) and then the value's signal.

import { any } from '../checks.js';
import { current_owner } from '../owner.js';
import { Derive, Signal, State } from '../signal.js';
import { call } from '../task.js';
import { bind } from './bind.js';
import { define, is_child } from './blueprint.js';
import { fields } from './fields.js';
import { as_children, fill } from './mount.js';
import { fixed, value } from './props.js';
import { built_into } from './range.js';

/** @type {import('./props.js').Check} */
const branch_check = (v) => (is_child(v) ? null : 'a widget, text or a function');

/** @type {import('./props.js').Check} */
const cases_check = (v) =>
    v !== null && typeof v === 'object' && Object.values(v).every(is_child)
        ? null
        : 'an object of widgets (or functions) by value';

/** `w.show(when, child, fallback)`: `child` while `when` is truthy, else `fallback`. */
export const show = define({
    type: 'show',
    content: ['when', 'child', 'fallback'],
    structure: true,
    props: { when: value(any), child: fixed(branch_check), fallback: fixed(branch_check) },
    build(bp, mount, range) {
        const { when, child, fallback } = bp.props;
        const choose = (/** @type {unknown} */ v) => (v ? child : fallback);
        branch(mount, built_into(range), when, (v) => Boolean(v), choose, 'w.show');
    },
});

/** `w.match(value, { [v]: widget }, fallback)`. */
export const match = define({
    type: 'match',
    content: ['value', 'cases', 'fallback'],
    structure: true,
    props: { value: value(any), cases: fixed(cases_check), fallback: fixed(branch_check) },
    build(bp, mount, range) {
        const cases = /** @type {Record<string, unknown>} */ (bp.props.cases ?? {});
        const choose = (/** @type {unknown} */ v) =>
            Object.hasOwn(cases, String(v)) ? cases[String(v)] : bp.props.fallback;
        branch(mount, built_into(range), bp.props.value, (v) => v, choose, 'w.match');
    },
});

/**
 * Fills `range` with the branch `choose` picks for `key_of(input)`, rebuilt only when that key
 * changes. The branch is built under the binding's run, so the next change disposes it.
 *
 * @param {import('./mount.js').Mount} mount
 * @param {import('./range.js').Range} range
 * @param {unknown} input a value, a signal or a function
 * @param {(v: unknown) => unknown} key_of
 * @param {(key: any) => unknown} choose returns the branch, if any
 * @param {string} what for the log
 */
function branch(mount, range, input, key_of, choose, what) {
    const current = as_signal(input);
    const key = new Derive(() => key_of(current.get()));
    bind(
        mount.owner,
        key,
        (k) => {
            range.clear();
            const chosen = choose(k);
            if (chosen == null) return;
            const owner = current_owner();
            const made =
                typeof chosen === 'function'
                    ? call(owner, `${what} branch`, chosen, fields(current), current)
                    : chosen;
            fill(range, as_children(made, `${what} branch`), mount.with_owner(owner));
        },
        what,
    );
}

/**
 * `input` as a signal: itself, a derive of a function, or a constant.
 *
 * @param {unknown} input
 * @returns {Signal}
 */
function as_signal(input) {
    if (input instanceof Signal) return input;
    if (typeof input === 'function') return new Derive(/** @type {() => unknown} */ (input));
    return new State(input);
}
