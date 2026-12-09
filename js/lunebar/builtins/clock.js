// `w.clock` (builtins.md): the date and time, ticking on the minute, or on the second when the
// format shows seconds. The calendar dropdown comes with #48.
import { time, time_zone } from '../format.js';
import { poll } from '../poll.js';
import { label } from '../widgets/label.js';
import { fixed } from '../widgets/props.js';
import { builtin } from './builtin.js';

/** @type {import('../widgets/props.js').Check} */
const format = (v) => (typeof v === 'string' ? null : 'a strftime format string');

/**
 * Whether a strftime format shows seconds: `%S`, `%T`, `%r`, and `%s` and `%c`, which include
 * them; GLib's flags (`%-S`) and `%%` are allowed for.
 *
 * @param {string} format
 */
export function has_seconds(format) {
    return /%[-_0^#]*[EO]?[STrsc]/.test(format.replaceAll('%%', ''));
}

/** `w.clock({ format, tooltip_format, timezone })`. */
export const clock = builtin({
    type: 'clock',
    options: { format: fixed(format), tooltip_format: fixed(format), timezone: fixed(time_zone) },
    render({ format = '%a %d %b  %H:%M', tooltip_format = '%A %d %B %Y', timezone }) {
        const every = has_seconds(format) ? 1 : 60;
        const now = poll(every, () => Date.now(), { align: true, init: Date.now() });
        const at = (/** @type {string} */ f) => () => time(now.get(), f, { timezone });
        return { child: label(at(format)), props: { tooltip: at(tooltip_format) } };
    },
});
