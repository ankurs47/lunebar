// `w.meter` (widgets.md, "Behaviour widgets"): an icon and a value, such as CPU use. `levels`
// compare the value's percent of `max` and become exclusive classes; `graph: n` adds a graph of
// the last n values, `progress: true` a level bar; `format: false` leaves out the value's text.
// The tooltip says the label and the value.

import * as formats from '../../helpers/format.js';
import { levels as level_classes } from '../../helpers/levels.js';
import { as_signal, Derive, is_writable } from '../../reactive/signal.js';
import { history } from '../../reactive/source.js';
import { any, boolean, number, one_of, positive, record_of, text } from '../../validate/checks.js';
import { current } from '../parts/text.js';
import { row } from '../primitives/box.js';
import { graph as graph_widget } from '../primitives/graph.js';
import { icon_check, icon as icon_widget } from '../primitives/icon.js';
import { label as label_widget } from '../primitives/label.js';
import { progress as progress_widget } from '../primitives/progress.js';
import { scroll_sign } from '../runtime/common.js';
import { tone_check } from '../runtime/common_props.js';
import { define_widget } from '../runtime/define.js';

/** @typedef {(v: number) => string} Format */

/** @type {import('../runtime/props.js').Check} */
export const format_check = (v) => {
    if (typeof v === 'function' || v === false) return null;
    const named = one_of('percent', 'bytes', 'duration', 'celsius')(v);
    return named && `${named}, a function or false`;
};

/** @type {import('../runtime/props.js').Check} */
const levels_check = record_of(
    number,
    'an object of thresholds by class name, such as { warning: 70, critical: 90 }',
);

/** @type {import('../runtime/props.js').Check} */
const graph_check = (v) =>
    Number.isInteger(v) && /** @type {number} */ (v) > 1 ? null : 'a number of values above 1';

/**
 * `w.meter(icon, value, { label, levels, below, max, step, format, graph, progress,
 * value_chars })`; `max` may change (a volume's highest level).
 */
export const meter = define_widget(
    'meter',
    {
        content: [icon_check, any],
        options: {
            label: text,
            levels: levels_check,
            below: boolean,
            max: number,
            step: positive,
            format: format_check,
            graph: graph_check,
            progress: boolean,
            value_chars: number,
            // The meter's tone reaches its icon, as a section's reaches its captions.
            tone: tone_check,
        },
        fixed: ['label', 'levels', 'below', 'step', 'format', 'graph', 'progress', 'value_chars'],
        render([icon, value], options) {
            const { label, step } = options;
            const v = as_signal(value);
            const max = new Derive(() => current(options.max ?? 100));
            // Unknown stays unknown: `100 * null` would show '0%' and reach `below` levels.
            const percent = new Derive(() => {
                const n = v.get();
                return typeof n === 'number' ? (100 * n) / max.get() : null;
            });
            const format = options.format ?? 'percent';
            const shown = format === false ? null : formatted(v, percent, format);
            const parts = meter_parts(icon, { v, max, shown, format }, options);
            const classes = options.levels
                ? level_classes(percent, options.levels, { below: options.below })
                : {};
            return row(parts, {
                class: classes,
                // On the root as a hook too; the row's own option, as rooted() leaves it.
                tone: options.tone,
                tooltip: () => [label, shown?.get()].filter((s) => s != null).join(' '),
                // Checked at the call: with a step, the value is writable.
                ...(step ? { on_scroll: scroll_by(value, step, () => max.peek()) } : {}),
            });
        },
    },
    {
        check: ([, value], { step }) =>
            step !== undefined && !is_writable(value)
                ? "'step' scrolls the value: give a writable signal"
                : null,
    },
);

/**
 * The meter's icon, label, bar, graph and value text, in that order; what the options leave out
 * is `false`. The icon takes the meter's tone; the value stays its own colour unless the caller
 * tints the whole meter (a variant).
 *
 * @param {any} icon
 * @param {{ v: any, max: any, shown: any, format: unknown }} read
 * @param {any} options
 */
function meter_parts(icon, { v, max, shown, format }, options) {
    const { label, graph, progress } = options;
    return [
        icon != null && icon_widget(icon, { tone: options.tone }),
        label != null && label_widget(label, { class: 'label', xalign: 0, hexpand: progress }),
        progress &&
            progress_widget(v, { max, marks: () => marks(options, max.get()), hexpand: true }),
        graph && graph_widget(history(v, graph), { kind: 'area', min: 0, max }),
        shown &&
            label_widget(shown, {
                class: 'value',
                xalign: 0,
                min_chars: options.value_chars ?? VALUE_CHARS[String(format)],
            }),
    ];
}

/**
 * A scroll handler stepping `value` within `0..max()`.
 *
 * @param {{ peek: () => number | null | undefined, set: (v: number) => unknown }} value
 * @param {number} step
 * @param {() => number} max
 */
export function scroll_by(value, step, max) {
    return (/** @type {string} */ dir) => {
        const next = stepped(value.peek(), dir, step, max());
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
 * @param {{ levels?: Record<string, number>, below?: boolean }} options
 * @param {number} max
 */
function marks({ levels, below = false }, max) {
    if (!levels || below) return undefined;
    return Object.fromEntries(Object.entries(levels).map(([k, t]) => [k, (t * max) / 100]));
}

/**
 * The value's text: a named format of the value (`percent` of `max`), or the user's function.
 *
 * @param {import('../../reactive/signal.js').Signal} v
 * @param {Derive} percent
 * @param {string | Format} format
 */
export function formatted(v, percent, format) {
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

/**
 * The widest text of a named format with a bounded width, the value's `value_chars` when not
 * given, so the value doesn't shift as it changes: `'100%'`.
 *
 * @type {Record<string, number>}
 */
const VALUE_CHARS = { percent: 4, celsius: 4 };
