// Reactive props (api.md, "Reactivity"): a plain value is applied once; a signal or a function is
// read by an effect, and applied again in each flush after
// what it read changes. A read that throws keeps the last value; a pending one applies the
// prop's empty value (api.md, "Pending").

import { report_at } from '../../core/site.js';
import { Effect } from '../../reactive/effect.js';
import { is_thenable, PENDING, Signal, untracked } from '../../reactive/signal.js';
import { mismatch } from '../../validate/arguments.js';
import { is_dynamic } from './props.js';

/**
 * Applies `value` now, and again whenever it changes if it's a signal or function, under `owner`.
 * `apply` and `on_pending` run untracked, with the binding as the current owner: what they make
 * is disposed before the next run.
 *
 * @param {import('../../reactive/owner.js').Owner} owner
 * @param {unknown} value
 * @param {(value: any) => void} apply
 * @param {string} what for the log: `"w.label 'text'"`
 * @param {() => void} [on_pending] while the value is pending
 */
export function bind(owner, value, apply, what, on_pending = () => {}) {
    if (!is_dynamic(value)) {
        apply(value);
        return;
    }
    const read = value instanceof Signal ? () => value.get() : value;
    const binding = owner.run(
        () =>
            new Effect(() => {
                let v;
                try {
                    v = read();
                } catch (e) {
                    if (e !== PENDING) throw e;
                    untracked(on_pending);
                    return;
                }
                if (is_thenable(v)) {
                    throw new Error(`${what} returned a Promise: use bar.effect or bar.poll`);
                }
                untracked(() => apply(v));
            }, what),
    );
    binding.execute();
}

/**
 * Binds each prop in `properties` straight to the GTK property it names.
 *
 * @param {import('./widget.js').Widget} widget
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 * @param {Record<string, string>} properties GTK property by prop
 */
export function bind_props(widget, bp, mount, properties) {
    for (const key in properties) {
        if (key in bp.props) bind_prop(bp, key, mount, (v) => widget.set(properties[key], v));
    }
}

/**
 * Binds the prop `key` of `bp`, checking each value it produces; a value that fails the check is
 * reported at the blueprint's site and not applied. While pending, `empty` is applied: by default
 * `undefined` where the check takes it (no text, no icon), else nothing.
 * Does nothing when the prop isn't given.
 *
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {string} key
 * @param {import('./mount.js').Mount} mount
 * @param {(value: any) => void} apply
 * @param {unknown} [empty] what a pending value applies
 */
export function bind_prop(bp, key, mount, apply, empty) {
    if (!(key in bp.props)) return;
    const { primitive } = bp;
    const { check } = primitive.props[key];
    const on_pending = () => {
        if (empty !== undefined || !check(undefined)) apply(empty);
    };
    bind(
        mount.owner,
        bp.props[key],
        (v) => {
            const expected = check(v);
            if (!expected) apply(v);
            else {
                const message = `w.${primitive.type}: ${mismatch(`'${key}'`, expected, v)}`;
                report_at(bp.site, message, 'a prop');
            }
        },
        `w.${primitive.type} '${key}'`,
        on_pending,
    );
}
