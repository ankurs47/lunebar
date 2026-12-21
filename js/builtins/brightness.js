// `w.brightness` (builtins.md): a display's level as an icon and percent, scrolled straight
// through `svc.brightness` with no OSD, and a dropdown with a mixer-style row per display
// (`bar.dropdowns.brightness`), which holds `live` so monitors read every 2 s while it shows.
// The display is the bar's own output's by default, else the first; hidden without one.

import { check, fields, format, icon, w } from '../lunebar/api.js';
import { service_of, service_with } from './source.js';

/**
 * @typedef {import('../lunebar/services/svc.js').BrightnessService} BrightnessService
 * @typedef {import('../lunebar/services/svc.js').BrightnessDisplay} BrightnessDisplay
 *
 * @typedef {object} BrightnessOptions
 * @property {object} [source] a service in place of `svc.brightness`
 */

/** @param {unknown} v */
const display_option = (v) => (typeof v === 'string' ? null : "'own', 'primary' or a display id");

/** `w.brightness({ display, scroll_step, percent, source })`. */
export const brightness = w.define('brightness', {
    options: {
        display: display_option,
        scroll_step: check.positive,
        percent: check.boolean,
        source: service_with('displays'),
    },
    fixed: ['display', 'scroll_step', 'percent', 'source'],
    render(_, { display = 'own', scroll_step = 5, percent = true, source }, context) {
        const b = /** @type {BrightnessService} */ (service_of(source, 'brightness'));
        const connector = context.output?.connector ?? null;
        const picked = () => pick(b.displays.get(), display, connector);
        const shown = fields(picked);
        const kind = () => picked()?.kind.get() ?? null;
        return w.meter(() => icon.brightness(shown.level.get()), shown.level, {
            // Of the default `max`, 100: the level as is, and `value_chars` so it doesn't shift.
            format: percent ? 'percent' : false,
            value_chars: percent ? 4 : undefined,
            step: scroll_step,
            class: { backlight: () => kind() === 'backlight', ddc: () => kind() === 'ddc' },
            visible: () => picked() !== null,
            tooltip: {
                title: () => shown.name.get() ?? 'Brightness',
                detail: () => format.percent(shown.level.get()),
                hints: { click: 'see every display', scroll: 'change it' },
            },
            dropdown: w.dropdown(() => brightness_list({ source })),
        });
    },
});

/**
 * The display `which` names among `displays`: `'own'` the one on `connector` (else the first),
 * `'primary'` the first, else the one with that id.
 *
 * @param {BrightnessDisplay[]} displays
 * @param {string} which
 * @param {string | null} connector
 * @returns {BrightnessDisplay | null}
 */
export function pick(displays, which, connector) {
    if (which === 'primary') return displays[0] ?? null;
    if (which !== 'own') return displays.find((d) => d.id === which) ?? null;
    return displays.find((d) => d.output.get() === connector) ?? displays[0] ?? null;
}

/**
 * The dropdown's content: a row per display, as the mixer's output row: the icon in a chip, the
 * name over the slider, and the percent.
 *
 * @param {BrightnessOptions} [options]
 */
export function brightness_list({ source } = {}) {
    const b = /** @type {BrightnessService} */ (
        service_of(/** @type {BrightnessService | undefined} */ (source), 'brightness')
    );
    // A `source` may have no intents to hold.
    if (typeof b.hold === 'function') b.hold('live');
    return w.column([w.each(b.displays, display_row)], {
        class: 'brightness_list',
        min_width: 280,
        // Hidden without a display, so a section around it collapses.
        visible: () => b.displays.get().length > 0,
    });
}

/** @param {BrightnessDisplay} d */
function display_row(d) {
    return w.level(d.level, {
        icon: () => icon.brightness(d.level.get()),
        name: d.name,
        class: { display: true, [d.kind.peek()]: true },
    });
}
