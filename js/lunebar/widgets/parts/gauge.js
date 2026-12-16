// `w.gauge` (widgets.md, "Parts"): a bar with its labels around it: a caption over the bar and
// its value, or the bounds of a range on each side (low, bar, high). A battery's level, a day's
// low and high, a process's share of a resource.
import { number, optional_number, text } from '../../checks.js';
import { as_signal, Derive } from '../../signal.js';
import { column, row } from '../box.js';
import { define_widget } from '../define.js';
import { label } from '../label.js';
import { format_check, formatted } from '../meter.js';
import { marks_check, progress } from '../progress.js';
import { current, text_label } from './text.js';

/** `w.gauge(value, { caption, low, high, min, max, marks, format })`. */
export const gauge = define_widget(
    'gauge',
    {
        content: [optional_number],
        options: {
            caption: text,
            low: text,
            high: text,
            min: number,
            max: number,
            marks: marks_check,
            format: format_check,
        },
        // A function `format` formats the value; reactive, it would be read as a getter.
        fixed: ['format'],
        render([value], { caption, low, high, min = 0, max = 100, marks, format }) {
            const v = as_signal(value);
            // The bounds may be reactive, as `w.meter`'s `max` is.
            const lo = () => current(min);
            const hi = () => current(max);
            const percent = new Derive(() => {
                const n = v.get();
                return typeof n === 'number' && hi() > lo()
                    ? (100 * (n - lo())) / (hi() - lo())
                    : null;
            });
            // The bar sits at its lower end while the value is unknown.
            const level = new Derive(() => (typeof v.get() === 'number' ? v.get() : lo()));
            const bar = progress(level, { min: lo, max: hi, marks, hexpand: true });
            const shown = caption !== undefined && format !== false;
            const value_label = shown
                ? label(formatted(v, percent, format ?? 'percent'), {
                      class: 'value',
                      xalign: 1,
                  })
                : null;
            if (caption !== undefined) {
                return column([
                    text_label(caption, 'caption'),
                    row([bar, value_label], { class: 'reading' }),
                ]);
            }
            return row([text_label(low, 'low'), bar, text_label(high, 'high', { xalign: 1 })]);
        },
    },
    {
        check: (_content, { caption, low, high }) =>
            caption !== undefined && (low !== undefined || high !== undefined)
                ? 'give the range bounds or a caption, not both'
                : null,
    },
);
