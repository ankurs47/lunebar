// `w.toggle` (widgets.md, "Behaviour widgets"): something on or off, such as a VPN. It shows its
// signal, `icons: [off, on]` and the one `selected` state; a click asks for the other state through
// `on_toggle(next)`, or sets a writable signal itself. When `on_toggle`'s Promise settles, a
// poll's `refresh()` is called, so the widget shows the outcome without waiting for the next tick.
import { any, callback, list_of, text } from '../checks.js';
import { as_signal, is_thenable, Signal, setter } from '../signal.js';
import { is_generator } from '../task.js';
import { define_widget } from './define.js';
import { icon_check, icon as icon_widget } from './icon.js';
import { label as label_widget } from './label.js';
import { module_widget } from './parts/module.js';

/** @type {import('./props.js').Check} */
const icon_list = list_of(icon_check, 'two icons, [off, on]');

/** @type {import('./props.js').Check} */
const icons_check = (v) =>
    Array.isArray(v) && v.length === 2 ? icon_list(v) : 'two icons, [off, on]';

/** `w.toggle(active, { icons, label, on_toggle })`. */
export const toggle = define_widget('toggle', {
    content: [any],
    options: { icons: icons_check, label: text, on_toggle: callback },
    fixed: ['icons', 'label', 'on_toggle'],
    render([active], { icons, label, on_toggle }) {
        const on = as_signal(active);
        setter(on, on_toggle, 'w.toggle', 'on_toggle');
        const parts = [
            icons && icon_widget(on.choose(icons[1], icons[0])),
            label != null && label_widget(label, { xalign: 0 }),
        ];
        return module_widget(parts, {
            class: { selected: () => Boolean(on.get()) },
            on_click: () => flip(on, on_toggle),
        });
    },
});

/**
 * Asks for the state after `on`'s through `on_toggle`, waiting for it, else sets `on`.
 *
 * @param {Signal} on writable unless `on_toggle` is given
 * @param {((next: boolean) => unknown) | undefined} on_toggle
 * @returns {Generator<unknown, void, unknown>}
 */
export function* flip(on, on_toggle) {
    const next = !on.peek();
    const result = setter(on, on_toggle, 'w.toggle', 'on_toggle')(next);
    if (!on_toggle) return;
    if (is_generator(result)) yield* result;
    else if (is_thenable(result)) yield result;
    // A poll's signal has `refresh`, to show the outcome without waiting for its next tick.
    /** @type {{ refresh?: () => void }} */ (on).refresh?.();
}
