// `w.meter` (widgets.md, "Behaviour widgets"): an icon and a value, such as CPU use. `levels`
// compare the value's percent of `max` and become exclusive classes; `graph: n` adds a graph of
// the last n values, `progress: true` a level bar; `format: false` leaves out the value's text.
// The tooltip says the label and the value.
import { builtin } from '../builtins/builtin.js';
import { any, boolean, number, one_of, record_of, text } from '../checks.js';
import * as formats from '../format.js';
import { levels as level_classes } from '../levels.js';
import { as_signal, Derive, is_writable } from '../signal.js';
import { history } from '../source.js';
import { row } from './box.js';
import { scroll_sign } from './common.js';
import { graph as graph_widget } from './graph.js';
import { icon_check, icon as icon_widget } from './icon.js';
import { label as label_widget } from './label.js';
import { progress as progress_widget } from './progress.js';
import { fixed, value } from './props.js';

/** @typedef {(v: number) => string} Format */

/** @type {import('./props.js').Check} */
const format_check = (v) => {
    if (typeof v === 'function' || v === false) return null;
    const named = one_of('percent', 'bytes', 'duration', 'celsius')(v);
    return named && `${named}, a function or false`;
};

/** @type {import('./props.js').Check} */
const levels_check = record_of(
    number,
    'an object of thresholds by class name, such as { warning: 70, critical: 90 }',
);

/** @type {import('./props.js').Check} */
const graph_check = (v) =>
    Number.isInteger(v) && /** @type {number} */ (v) > 1 ? null : 'a number of values above 1';

/** @type {import('./props.js').Check} */
const step_check = (v) => (typeof v === 'number' && v > 0 ? null : 'a number above 0');

/** `w.meter(icon, value, { label, levels, below, max, step, format, graph, progress })`. */
export const meter = builtin({
    type: 'meter',
    content: ['icon', 'value'],
    options: {
        icon: value(icon_check),
        value: value(any),
        label: fixed(text),
        levels: fixed(levels_check),
        below: fixed(boolean),
        max: fixed(number),
        step: fixed(step_check),
        format: fixed(format_check),
        graph: fixed(graph_check),
        progress: fixed(boolean),
    },
    check: (props) =>
        'step' in props && !is_writable(props.value)
            ? "'step' scrolls the value: give a writable signal"
            : null,
    render(options) {
        const { icon, label, max = 100, step, graph, progress } = options;
        const v = as_signal(options.value);
        // Unknown stays unknown: `100 * null` would show '0%' and reach `below` levels.
        const percent = new Derive(() => {
            const n = v.get();
            return typeof n === 'number' ? (100 * n) / max : null;
        });
        const format = options.format ?? 'percent';
        const shown = format === false ? null : formatted(v, percent, format);
        // Left-aligned in the width CSS gives it, so the widget keeps its place as it changes.
        const parts = [
            icon != null && icon_widget(icon),
            label != null && label_widget(label, { class: 'label', xalign: 0, hexpand: progress }),
            progress && progress_widget(v, { max, marks: marks(options), hexpand: true }),
            graph && graph_widget(history(v, graph), { kind: 'area', min: 0, max }),
            shown && label_widget(shown, { class: 'value', xalign: 0 }),
        ];
        const classes = options.levels
            ? level_classes(percent, options.levels, { below: options.below })
            : {};
        /** @type {Record<string, unknown>} */
        const props = { tooltip: () => [label, shown?.get()].filter((s) => s != null).join(' ') };
        if (step) props.on_scroll = scroll_by(options.value, step, max);
        return { child: row(parts, { class: classes }), props };
    },
});

/**
 * A scroll handler stepping `value` within `0..max`.
 *
 * @param {{ peek: () => number | null | undefined, set: (v: number) => unknown }} value
 * @param {number} step
 * @param {number} max
 */
export function scroll_by(value, step, max) {
    return (/** @type {string} */ dir) => {
        const next = stepped(value.peek(), dir, step, max);
        if (next !== null) value.set(next);
    };
}

/**
 * The level one scroll step from `level`: up and right raise. Null while the level is unknown.
 *
 * @param {number | null | undefined} level
 * @param {string} dir
 * @param {number} step
 * @param {number} max
 */
export function stepped(level, dir, step, max) {
    if (level == null) return null;
    const raised = scroll_sign(dir) > 0;
    // Back onto the step grid, so 47 goes to 50 and 45.
    const next = raised
        ? Math.floor(level / step + 1e-9) * step + step
        : Math.ceil(level / step - 1e-9) * step - step;
    return Math.min(Math.max(next, 0), Math.max(max, 0));
}

/**
 * The level bar's marks: `levels` in the value's units. A bar's bands lie above each mark, so
 * `below` levels have none.
 *
 * @param {{ levels?: Record<string, number>, below?: boolean, max?: number }} options
 */
function marks({ levels, below = false, max = 100 }) {
    if (!levels || below) return undefined;
    return Object.fromEntries(Object.entries(levels).map(([k, t]) => [k, (t * max) / 100]));
}

/**
 * The value's text: a named format of the value (`percent` of `max`), or the user's function.
 *
 * @param {import('../signal.js').Signal} v
 * @param {Derive} percent
 * @param {string | Format} format
 */
function formatted(v, percent, format) {
    if (typeof format === 'function') return v.map(format);
    if (format === 'percent') return percent.map(formats.percent);
    // Checked: one of the named formats.
    return v.map(NAMED[/** @type {keyof typeof NAMED} */ (format)]);
}

/** The named formats besides `percent`, each a function of the value alone. */
const NAMED = {
    bytes: formats.bytes,
    duration: (/** @type {number | null} */ s) => formats.duration(s),
    celsius: formats.celsius,
};
