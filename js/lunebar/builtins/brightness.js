// `w.brightness` (builtins.md): a display's level as an icon and percent, scrolled straight
// through `svc.brightness` with no OSD, and a dropdown with a slider and presets per display
// (`bar.dropdowns.brightness`), which holds `live` so monitors read every 2 s while it shows.
// The display is the bar's own output's by default, else the first; hidden without one.

import { check, fields, format, icon, w } from '../index.js';
import { service_of, service_with } from './source.js';

/**
 * @typedef {import('../svc.js').BrightnessService} BrightnessService
 * @typedef {import('../svc.js').BrightnessDisplay} BrightnessDisplay
 *
 * @typedef {object} BrightnessOptions
 * @property {number[]} [presets] levels offered as buttons under each slider
 * @property {object} [source] a service in place of `svc.brightness`
 */

const PRESETS = [10, 25, 50, 75, 100];

/** @param {unknown} v */
const display_option = (v) => (typeof v === 'string' ? null : "'own', 'primary' or a display id");

/** @param {unknown} v */
const presets_option = (v) =>
    Array.isArray(v) && v.every((p) => typeof p === 'number' && p >= 0 && p <= 100)
        ? null
        : 'a list of levels from 0 to 100';

/** `w.brightness({ display, scroll_step, percent, presets, source })`. */
export const brightness = w.define('brightness', {
    options: {
        display: display_option,
        scroll_step: check.number,
        percent: check.boolean,
        presets: presets_option,
        source: service_with('displays'),
    },
    fixed: ['display', 'scroll_step', 'percent', 'presets', 'source'],
    render(_, { display = 'own', scroll_step = 5, percent = true, presets, source }, context) {
        const b = /** @type {BrightnessService} */ (service_of(source, 'brightness'));
        const connector = context.output?.connector ?? null;
        const picked = () => pick(b.displays.get(), display, connector);
        const shown = fields(picked);
        const kind = () => picked()?.kind.get() ?? null;
        return w.meter(() => icon.brightness(shown.level.get()), shown.level, {
            format: percent && ((/** @type {number | null} */ v) => format.percent(v)),
            step: scroll_step,
            class: { backlight: () => kind() === 'backlight', ddc: () => kind() === 'ddc' },
            visible: () => picked() !== null,
            tooltip: () =>
                `${shown.name.get() ?? 'Brightness'} ${format.percent(shown.level.get())} · scroll to change`,
            dropdown: w.dropdown(() => brightness_list({ presets, source })),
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
 * The dropdown's content: each display's name over a slider, then the presets.
 *
 * @param {BrightnessOptions} [options]
 */
export function brightness_list({ presets = PRESETS, source } = {}) {
    const b = /** @type {BrightnessService} */ (
        service_of(/** @type {BrightnessService | undefined} */ (source), 'brightness')
    );
    // A `source` may have no intents to hold.
    if (typeof b.hold === 'function') b.hold('live');
    const row_of = (/** @type {BrightnessDisplay} */ d) => display_row(d, presets);
    return w.column(
        [w.label('Brightness', { class: 'caption', xalign: 0 }), w.each(b.displays, row_of)],
        { class: 'brightness_list' },
    );
}

/**
 * @param {BrightnessDisplay} d
 * @param {number[]} presets
 */
function display_row(d, presets) {
    const preset = (/** @type {number} */ p) =>
        w.button(w.label(format.percent(p)), {
            class: { active: () => d.level.get() === p },
            hexpand: true,
            on_click: () => d.level.set(p),
        });
    return w.column(
        [
            w.level(d.level, { icon: () => icon.brightness(d.level.get()), name: d.name }),
            w.row(presets.map(preset), { class: 'presets' }),
        ],
        { class: { display: true, [d.kind.peek()]: true } },
    );
}
