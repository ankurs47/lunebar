// `w.clock` (builtins.md): the date and time, ticking on the minute, or on the second when the
// format shows seconds; a click opens the calendar.
import { format, poll, w } from '../lunebar/api.js';
import { calendar, calendar_option } from './calendar.js';

/** @param {unknown} v */
const strftime = (v) => (typeof v === 'string' ? null : 'a strftime format string');

/** @param {unknown} v */
function time_zone(v) {
    try {
        format.time(0, '', { timezone: /** @type {string} checked by format.time */ (v) });
        return null;
    } catch {
        return "an IANA time zone, such as 'Europe/Berlin'";
    }
}

/**
 * Whether a strftime format shows seconds: `%S`, `%T`, `%r`, and `%s` and `%c`, which include
 * them; GLib's flags (`%-S`) and `%%` are allowed for.
 *
 * @param {string} format
 */
export function has_seconds(format) {
    return /%[-_0^#]*[EO]?[STrsc]/.test(format.replaceAll('%%', ''));
}

/** `w.clock({ format, tooltip_format, timezone, calendar })`. */
export const clock = w.define('clock', {
    options: {
        format: strftime,
        tooltip_format: strftime,
        timezone: time_zone,
        calendar: calendar_option,
    },
    fixed: ['format', 'tooltip_format', 'timezone', 'calendar'],
    render(_, options) {
        const { format: shown = '%a %d %b  %H:%M', tooltip_format = '%A %d %B %Y' } = options;
        const { timezone, calendar: dropdown = {} } = options;
        const every = has_seconds(shown) ? 1 : 60;
        const now = poll(every, () => Date.now(), { align: true, init: Date.now() });
        const at = (/** @type {string} */ f) => () => format.time(now.get(), f, { timezone });
        return w.label(at(shown), {
            tooltip: at(tooltip_format),
            dropdown: dropdown && w.dropdown(() => calendar({ ...dropdown, timezone })),
        });
    },
});
