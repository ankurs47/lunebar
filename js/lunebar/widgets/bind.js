// Reactive props (api.md, "Reactivity"): a plain value is applied once; a signal or a function is
// read by a binding, an effect that may not set signals, and applied again in each flush after
// what it read changes. A read that throws keeps the last value.
import { Effect } from '../effect.js';
import { report } from '../report.js';
import { is_thenable, Signal, untracked } from '../signal.js';
import { mismatch } from './blueprint.js';
import { is_dynamic } from './props.js';
import { error_at } from './site.js';

/** An effect for a prop: setting a signal in it is an error, as in a derive. */
class Binding extends Effect {
    pure = true;
}

/**
 * Applies `value` now, and again whenever it changes if it's a signal or function, under `owner`.
 * `apply` runs untracked, with the binding as the current owner: what it makes is disposed before
 * the next apply.
 *
 * @param {import('../owner.js').Owner} owner
 * @param {unknown} value
 * @param {(value: any) => void} apply
 * @param {string} what for the log: `"w.label 'text'"`
 */
export function bind(owner, value, apply, what) {
    if (!is_dynamic(value)) {
        apply(value);
        return;
    }
    const read = value instanceof Signal ? () => value.get() : value;
    const binding = owner.run(
        () =>
            new Binding(() => {
                const v = read();
                if (is_thenable(v)) {
                    throw new Error(`${what} returned a Promise: use bar.effect or bar.poll`);
                }
                untracked(() => apply(v));
            }, what),
    );
    binding.execute();
}

/**
 * Binds the prop `key` of `bp`, checking each value it produces; a value that fails the check is
 * reported at the blueprint's site and not applied. Does nothing when the prop isn't given.
 *
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {string} key
 * @param {import('./mount.js').Mount} mount
 * @param {(value: any) => void} apply
 */
export function bind_prop(bp, key, mount, apply) {
    if (!(key in bp.props)) return;
    const { primitive } = bp;
    const { check } = primitive.props[key];
    bind(
        mount.owner,
        bp.props[key],
        (v) => {
            const expected = check(v);
            if (!expected) apply(v);
            else report(error_at(bp.site, mismatch(primitive, key, expected, v)), 'a prop');
        },
        `w.${primitive.type} '${key}'`,
    );
}
