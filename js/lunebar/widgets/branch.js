// `w.show` and `w.match` (widgets.md): a child chosen by a value, built only while it's chosen and
// disposed, with everything it made, when it isn't. They insert into the container they sit in.
import { current_owner } from '../owner.js';
import { Derive, Signal } from '../signal.js';
import { call } from '../task.js';
import { bind } from './bind.js';
import { define } from './blueprint.js';
import { as_children, fill } from './mount.js';
import { any, callback, fixed, value } from './props.js';

/** @type {import('./props.js').Check} */
const cases_check = (v) =>
    v !== null && typeof v === 'object' && Object.values(v).every((f) => typeof f === 'function')
        ? null
        : 'an object of functions by value';

/** `w.show({ when, child, fallback })`: `child()` while `when` is truthy, else `fallback()`. */
export const show = define({
    type: 'show',
    main: null,
    children: 'none',
    structure: true,
    props: { when: value(any), child: fixed(callback), fallback: fixed(callback) },
    build(bp, mount, range) {
        const { when, child, fallback } = bp.props;
        const truthy = (/** @type {unknown} */ v) => Boolean(v);
        branch(mount, range, when, truthy, (on) => (on ? child : fallback), 'w.show');
    },
});

/** `w.match({ value, cases: { [v]: () => widget }, default })`. */
export const match = define({
    type: 'match',
    main: null,
    children: 'none',
    structure: true,
    props: { value: value(any), cases: fixed(cases_check), default: fixed(callback) },
    build(bp, mount, range) {
        const cases = /** @type {Record<string, Function>} */ (bp.props.cases ?? {});
        const choose = (/** @type {unknown} */ v) =>
            Object.hasOwn(cases, String(v)) ? cases[String(v)] : bp.props.default;
        branch(mount, range, bp.props.value, (v) => v, choose, 'w.match');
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
 * @param {(key: any) => unknown} choose returns the branch function, if any
 * @param {string} what for the log
 */
function branch(mount, range, input, key_of, choose, what) {
    const read = input instanceof Signal ? () => input.get() : input;
    const key = typeof read === 'function' ? new Derive(() => key_of(read())) : key_of(input);
    bind(
        mount.owner,
        key,
        (k) => {
            range.clear();
            const fn = choose(k);
            if (typeof fn !== 'function') return;
            const owner = current_owner();
            const children = as_children(call(owner, `${what} branch`, fn), `${what} branch`);
            fill(range, children, mount.with_owner(owner));
        },
        what,
    );
}
