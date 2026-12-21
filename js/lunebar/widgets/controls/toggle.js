// `w.toggle` (widgets.md, "Behaviour widgets"): something on or off, such as a VPN. It shows its
// signal, `icons: [off, on]` (each an icon or a function giving one) and the one `selected` state; a click asks for the other state through
// `on_toggle(next)`, or sets a writable signal itself. When `on_toggle`'s Promise settles, a
// poll's `refresh()` is called, so the widget shows the outcome without waiting for the next tick.

import { as_signal, is_thenable, Signal, setter } from '../../reactive/signal.js';
import { is_generator } from '../../reactive/task.js';
import { any, callback, list_of, text } from '../../validate/checks.js';
import { column, row } from '../primitives/box.js';
import { icon_check, icon as icon_widget } from '../primitives/icon.js';
import { label as label_widget } from '../primitives/label.js';
import { note as note_widget } from '../primitives/text.js';
import { needs_setter } from '../runtime/common.js';
import { define_widget } from '../runtime/define.js';

/** An icon, or a function giving one, for an icon that follows a signal (Wi-Fi's strength). */
/** @type {import('../runtime/props.js').Check} */
const icon_or_function = (v) => (typeof v === 'function' ? null : icon_check(v));

/** @type {import('../runtime/props.js').Check} */
const icon_list = list_of(icon_or_function, 'two icons, [off, on]');

/** @type {import('../runtime/props.js').Check} */
const icons_check = (v) =>
    Array.isArray(v) && v.length === 2 ? icon_list(v) : 'two icons, [off, on]';

/** `w.toggle(active, { icons, label, note, on_toggle })`; `note`: a second line under the label. */
export const toggle = define_widget(
    'toggle',
    {
        content: [any],
        options: { icons: icons_check, label: text, note: text, on_toggle: callback },
        fixed: ['icons', 'label', 'on_toggle'],
        render([active], { icons, label, note, on_toggle }) {
            const on = as_signal(active);
            const name = label != null && label_widget(label, { xalign: 0 });
            const parts = [
                icons &&
                    icon_widget(() => {
                        const shown = icons[on.get() ? 1 : 0];
                        return typeof shown === 'function' ? shown() : shown;
                    }),
                note != null
                    ? column([name, note_widget(note, { xalign: 0, max_chars: 24 })], {
                          class: 'titles',
                          valign: 'center',
                      })
                    : name,
            ];
            return row(parts, {
                class: { selected: () => Boolean(on.get()) },
                on_click: () => flip(on, on_toggle),
            });
        },
    },
    { check: needs_setter('on_toggle') },
);

/**
 * Asks for the state after `on`'s through `on_toggle`, waiting for it, else sets `on`.
 *
 * @param {Signal} on writable unless `on_toggle` is given
 * @param {((next: boolean) => unknown) | undefined} on_toggle
 * @returns {Generator<unknown, void, unknown>}
 */
export function* flip(on, on_toggle) {
    const next = !on.peek();
    const set = setter(on, on_toggle, 'w.toggle', 'on_toggle');
    if (!on_toggle) {
        set(next);
        return;
    }
    try {
        const result = set(next);
        if (is_generator(result)) yield* result;
        else if (is_thenable(result)) yield result;
    } finally {
        // A poll's signal has `refresh`, to show the outcome (a failure too) without waiting for
        // its next tick.
        /** @type {{ refresh?: () => void }} */ (on).refresh?.();
    }
}
