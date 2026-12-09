// `w.clock` (builtins.md): the date and time, ticking on the minute, or on the second when the
// format shows seconds. The calendar dropdown comes with #48.
import { format, poll, w } from '../index.js';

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

/** `w.clock({ format, tooltip_format, timezone })`. */
export const clock = w.define('clock', {
    options: { format: strftime, tooltip_format: strftime, timezone: time_zone },
    fixed: ['format', 'tooltip_format', 'timezone'],
    render(_, { format: shown = '%a %d %b  %H:%M', tooltip_format = '%A %d %B %Y', timezone }) {
        const every = has_seconds(shown) ? 1 : 60;
        const now = poll(every, () => Date.now(), { align: true, init: Date.now() });
        const at = (/** @type {string} */ f) => () => format.time(now.get(), f, { timezone });
        return w.label(at(shown), { tooltip: at(tooltip_format) });
    },
});
