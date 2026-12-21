// `w.cycle` (widgets.md, "Behaviour widgets"): one of a list of choices, such as a power
// profile. A click picks the next (round from the last to the first); scrolling up or right steps
// toward the last and stops at the ends. Hidden while the value is null. The current choice is a
// class, and its tone (from `tones`) tints the icon.

import { is_plain_object } from '../../core/util.js';
import { as_signal, changing, Signal, setter } from '../../reactive/signal.js';
import { any, boolean, callback, number, record_of } from '../../validate/checks.js';
import { row } from '../primitives/box.js';
import { icon as icon_widget } from '../primitives/icon.js';
import { label } from '../primitives/label.js';
import { needs_setter, scroll_sign } from '../runtime/common.js';
import { define_widget } from '../runtime/define.js';

/** @type {import('../runtime/props.js').Check} */
const by_choice = record_of(any, 'an object by choice');

/** @type {import('../runtime/props.js').Check} */
const icons_check = (v) =>
    is_plain_object(v) || typeof v === 'function' ? null : 'an object by choice, or a function';

/** `w.cycle(value, choices, { names, icons, tones, label, label_chars, on_change })`. */
export const cycle = define_widget(
    'cycle',
    {
        content: [any, any],
        options: {
            names: by_choice,
            icons: icons_check,
            tones: icons_check,
            label: boolean,
            label_chars: number,
            on_change: callback,
        },
        fixed: ['names', 'icons', 'tones', 'label', 'label_chars', 'on_change'],
        render(
            [given, choices],
            { names = {}, icons, tones, label: labelled = true, label_chars, on_change },
        ) {
            const current = as_signal(given);
            const list = as_signal(choices);
            const choose = chooser(current, on_change);
            const key = () => String(current.get() ?? '');
            const icon_of = lookup(icons);
            const tone_of = lookup(tones);
            const name_of = lookup(names);
            const parts = [
                icons &&
                    icon_widget(() => icon_of(current.get()) ?? null, {
                        tone: () => tone_of(current.get()) ?? null,
                    }),
                labelled &&
                    label(() => name_of(key()) ?? key(), {
                        class: 'name',
                        xalign: 0,
                        min_chars: label_chars,
                    }),
            ];
            return row(parts, {
                class: key,
                visible: () => current.get() != null,
                on_click: () => choose(next(list.peek(), current.peek())),
                on_scroll: (/** @type {string} */ dir) =>
                    choose(stepped(list.peek(), current.peek(), dir)),
            });
        },
    },
    { check: needs_setter('on_change') },
);

/**
 * A choice's entry in `table`, an object by choice or a function; none when `table` is absent.
 *
 * @template T
 * @param {Record<string, T> | ((choice: string) => T) | undefined} table
 * @returns {(choice: string) => T | undefined}
 */
function lookup(table) {
    if (typeof table === 'function') return table;
    return (choice) => (table && Object.hasOwn(table, choice) ? table[choice] : undefined);
}

/**
 * What picks a choice: `on_change`, else setting `current`; a choice it already has is skipped.
 *
 * @param {Signal} current
 * @param {((choice: unknown) => unknown) | undefined} on_change
 */
function chooser(current, on_change) {
    return changing(current, setter(current, on_change, 'w.cycle', 'on_change'));
}

/**
 * The choice after `current`, round from the last to the first.
 *
 * @param {unknown} choices
 * @param {unknown} current
 */
export function next(choices, current) {
    if (!Array.isArray(choices) || choices.length === 0) return null;
    return choices[(choices.indexOf(current) + 1) % choices.length];
}

/**
 * The choice one scroll step from `current`: up and right toward the last, stopping at the ends.
 *
 * @param {unknown} choices
 * @param {unknown} current
 * @param {string} dir
 */
export function stepped(choices, current, dir) {
    if (!Array.isArray(choices)) return null;
    const at = choices.indexOf(current);
    if (at < 0) return null;
    return choices[Math.min(Math.max(at + scroll_sign(dir), 0), choices.length - 1)];
}
