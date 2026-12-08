// `w.cycle` (widgets.md, "Behaviour widgets"): one of a list of choices, such as a power
// profile. A click picks the next (round from the last to the first); scrolling up or right steps
// toward the last and stops at the ends. Hidden while the value is null. The current choice is a
// class, so CSS can colour each.
import { builtin } from '../builtins/builtin.js';
import { any, boolean, callback } from '../checks.js';
import { is_plain_object } from '../config.js';
import { as_signal, Signal } from '../signal.js';
import { row } from './box.js';
import { icon as icon_widget } from './icon.js';
import { label } from './label.js';
import { fixed, value } from './props.js';

/** @type {import('./props.js').Check} */
const by_choice = (v) => (is_plain_object(v) ? null : 'an object by choice');

/** @type {import('./props.js').Check} */
const icons_check = (v) =>
    is_plain_object(v) || typeof v === 'function' ? null : 'an object by choice, or a function';

/** `w.cycle(value, choices, { names, icons, label, on_change })`. */
export const cycle = builtin({
    type: 'cycle',
    content: ['value', 'choices'],
    options: {
        value: value(any),
        choices: value(any),
        names: fixed(by_choice),
        icons: fixed(icons_check),
        label: fixed(boolean),
        on_change: fixed(callback),
    },
    render({ value: given, choices, names = {}, icons, label: labelled = true, on_change }) {
        const current = as_signal(given);
        const list = as_signal(choices);
        const choose = chooser(current, on_change);
        const key = () => String(current.get() ?? '');
        const icon_of = typeof icons === 'function' ? icons : (/** @type {string} */ k) => icons[k];
        const parts = [
            icons && icon_widget(() => icon_of(current.get()) ?? null),
            labelled && label(() => names[key()] ?? key(), { class: 'name', xalign: 0 }),
        ];
        return {
            child: row(parts, { class: key }),
            props: {
                visible: () => current.get() != null,
                on_click: () => choose(next(list.peek(), current.peek())),
                on_scroll: (/** @type {string} */ dir) =>
                    choose(stepped(list.peek(), current.peek(), dir)),
            },
        };
    },
});

/**
 * What picks a choice: `on_change`, else setting `current`; a choice it already has is skipped.
 *
 * @param {Signal} current
 * @param {((choice: unknown) => unknown) | undefined} on_change
 */
function chooser(current, on_change) {
    const set = on_change ?? /** @type {{ set?: (v: unknown) => void }} */ (current).set;
    if (!set) throw new Error('w.cycle: give on_change, or a writable signal to set');
    return (/** @type {unknown} */ choice) => {
        if (choice !== null && choice !== current.peek()) return set.call(current, choice);
    };
}

/**
 * The choice after `current`, round from the last to the first.
 *
 * @param {unknown[]} choices
 * @param {unknown} current
 */
export function next(choices, current) {
    if (choices.length === 0) return null;
    return choices[(choices.indexOf(current) + 1) % choices.length];
}

/**
 * The choice one scroll step from `current`: up and right toward the last, stopping at the ends.
 *
 * @param {unknown[]} choices
 * @param {unknown} current
 * @param {string} dir
 */
export function stepped(choices, current, dir) {
    const at = choices.indexOf(current);
    if (at < 0) return null;
    const step = dir === 'up' || dir === 'right' ? 1 : -1;
    return choices[Math.min(Math.max(at + step, 0), choices.length - 1)];
}
