// `w.toggle` (widgets.md, "Behaviour widgets"): something on or off, such as a VPN. It shows its
// signal, `icons: [off, on]` and `.active`; a click asks for the other state through
// `on_toggle(next)`, or sets a writable signal itself. When `on_toggle`'s Promise settles, a
// poll's `refresh()` is called, so the widget shows the outcome without waiting for the next tick.
import { builtin } from '../builtins/builtin.js';
import { any, callback, list_of, text } from '../checks.js';
import { as_signal, is_thenable, Signal } from '../signal.js';
import { is_generator } from '../task.js';
import { row } from './box.js';
import { icon_check, icon as icon_widget } from './icon.js';
import { label as label_widget } from './label.js';
import { fixed, value } from './props.js';

/** @type {import('./props.js').Check} */
const icon_list = list_of(icon_check, 'two icons, [off, on]');

/** @type {import('./props.js').Check} */
const icons_check = (v) =>
    Array.isArray(v) && v.length === 2 ? icon_list(v) : 'two icons, [off, on]';

/** `w.toggle(active, { icons, label, on_toggle })`. */
export const toggle = builtin({
    type: 'toggle',
    content: ['active'],
    options: {
        active: value(any),
        icons: fixed(icons_check),
        label: fixed(text),
        on_toggle: fixed(callback),
    },
    render({ active, icons, label, on_toggle }) {
        const on = as_signal(active);
        if (!on_toggle && !(/** @type {{ set?: unknown }} */ (on).set)) {
            throw new Error('w.toggle: give on_toggle, or a writable signal to set');
        }
        const parts = [
            icons && icon_widget(on.choose(icons[1], icons[0])),
            label != null && label_widget(label, { xalign: 0 }),
        ];
        return {
            child: row(parts, { class: { active: () => Boolean(on.get()) } }),
            props: { on_click: () => flip(on, on_toggle) },
        };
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
    const target = /** @type {{ set?: (v: unknown) => void, refresh?: () => void }} */ (on);
    if (!on_toggle) {
        target.set?.(next);
        return;
    }
    const result = on_toggle(next);
    if (is_generator(result)) yield* result;
    else if (is_thenable(result)) yield result;
    target.refresh?.();
}
