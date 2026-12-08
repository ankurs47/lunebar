// `w.power_profile` (builtins.md): the CPU power profile as an icon and a short name. A click goes
// to the next profile, round from performance to saver; scrolling steps toward saver or
// performance and stops at the ends. No dropdown. Hidden without power-profiles-daemon. The
// picker, `profile_segments`, is `bar.dropdowns.power_profiles` for a config's own panel.

import { boolean } from '../checks.js';
import { is_plain_object } from '../config.js';
import { icon } from '../icons/icon.js';
import { svc } from '../svc.js';
import { row } from '../widgets/box.js';
import { button } from '../widgets/button.js';
import { cycle } from '../widgets/cycle.js';
import { each } from '../widgets/each.js';
import { icon as icon_widget } from '../widgets/icon.js';
import { label } from '../widgets/label.js';
import { fixed } from '../widgets/props.js';
import { builtin } from './builtin.js';
import { service_with } from './windows.js';

/** @typedef {import('../svc.js').PowerService} PowerService */

/** The bar's short names, padded to one width. */
const NAMES = { 'power-saver': 'Saver', balanced: 'Bal', performance: 'Perf' };

/** The whole words, for tooltips and the picker. */
const TITLES = { 'power-saver': 'Power saver', balanced: 'Balanced', performance: 'Performance' };

/**
 * A profile's icon; balanced for one the daemon adds that Lunebar doesn't know.
 *
 * @param {string | null} profile
 */
export function profile_icon(profile) {
    if (profile === 'power-saver') return icon.power_saver;
    if (profile === 'performance') return icon.power_performance;
    return icon.power_balanced;
}

/** @param {string} profile */
export const profile_title = (profile) =>
    /** @type {Record<string, string>} */ (TITLES)[profile] ?? profile;

/** @type {import('../widgets/props.js').Check} */
const names_check = (v) =>
    is_plain_object(v) &&
    Object.values(/** @type {object} */ (v)).every((n) => typeof n === 'string')
        ? null
        : "an object of names by profile, such as { balanced: 'Bal' }";

/** `w.power_profile({ label, names, source })`. */
export const power_profile = builtin({
    type: 'power_profile',
    options: {
        label: fixed(boolean),
        names: fixed(names_check),
        source: fixed(service_with('profile')),
    },
    render({ label: labelled = true, names = {}, source }) {
        const power = /** @type {PowerService} */ (source ?? svc.power);
        // CSS gives the name the width of the longest, so switching doesn't move the bar.
        return {
            child: cycle(power.profile, power.profiles, {
                names: { ...NAMES, ...names },
                icons: profile_icon,
                label: labelled,
                class: { degraded: () => power.degraded.get() !== null },
            }),
            props: { tooltip: () => tooltip(power.profile.get(), power.degraded.get()) },
        };
    },
});

/**
 * @param {string | null} profile
 * @param {string | null} degraded
 */
function tooltip(profile, degraded) {
    const held = degraded ? `, ${held_back(degraded).toLowerCase()}` : '';
    return `Power profile: ${profile_title(profile ?? '')}${held} · click to cycle · scroll to step`;
}

/**
 * "Held back (lap detected)".
 *
 * @param {string} degraded the daemon's reason
 */
function held_back(degraded) {
    return `Held back (${degraded.replaceAll('-', ' ')})`;
}

/**
 * @param {PowerService} power
 * @param {string | null} profile
 */
function choose(power, profile) {
    if (profile !== null && profile !== power.profile.peek()) power.profile.set(profile);
}

/**
 * The profiles as segments, the current one lit; a click picks one. Hidden while there are none.
 * `bar.dropdowns.power_profiles`.
 *
 * @param {{ source?: PowerService }} [options] `source`: a service in place of `svc.power`
 */
export function profile_segments({ source } = {}) {
    const power = source ?? svc.power;
    const segment = (/** @type {string} */ p) =>
        button(row([icon_widget(profile_icon(p)), label(profile_title(p))]), {
            class: { segment: true, [p]: true, active: () => power.profile.get() === p },
            hexpand: true,
            tooltip: () => {
                const degraded = /** @type {string | null} */ (power.degraded.get());
                return power.profile.get() === p && degraded ? held_back(degraded) : null;
            },
            on_click: () => choose(power, p),
        });
    return row([each(power.profiles, segment, { key: (/** @type {string} */ p) => p })], {
        class: 'segments',
        homogeneous: true,
        visible: () => power.profiles.get().length > 0,
    });
}
