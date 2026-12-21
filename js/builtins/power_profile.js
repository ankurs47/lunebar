// `w.power_profile` (builtins.md): the CPU power profile as an icon and a short name. A click goes
// to the next profile, round from performance to saver; scrolling steps toward saver or
// performance and stops at the ends. No dropdown. Hidden without power-profiles-daemon. The
// picker, `profile_choices`, is `bar.dropdowns.power_profiles` for a config's own panel.

import { check, icon, w } from '../lunebar/api.js';
import { service_of, service_with } from './source.js';

/** @typedef {import('../lunebar/services/svc.js').PowerService} PowerService */

/** The bar's short names, padded to one width. */
const NAMES = { 'power-saver': 'Saver', balanced: 'Bal', performance: 'Perf' };

/** The whole words, for tooltips and the picker. */
const TITLES = { 'power-saver': 'Power saver', balanced: 'Balanced', performance: 'Performance' };

/**
 * Each profile's meaning: saving green, balanced cool, performance the accent. Not danger or
 * warning: a profile picked on purpose is no alarm, and `warning` says the daemon holds one back.
 */
const TONES = /** @type {Record<string, string>} */ ({
    'power-saver': 'success',
    balanced: 'info',
    performance: 'accent',
});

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

/** `w.power_profile({ label, names, source })`. */
export const power_profile = w.define('power_profile', {
    options: {
        label: check.boolean,
        names: check.record_of(check.string),
        source: service_with('profile'),
    },
    fixed: ['label', 'names', 'source'],
    render(_, { label: labelled = true, names = {}, source }) {
        const power = /** @type {PowerService} */ (service_of(source, 'power'));
        // The name keeps the width of the longest, so switching doesn't move the bar; the icon
        // reads the profile's meaning, caution while the daemon holds one back.
        return w.cycle(power.profile, power.profiles, {
            names: { ...NAMES, ...names },
            icons: profile_icon,
            tones: (/** @type {string} */ profile) =>
                power.degraded.get() !== null ? 'warning' : (TONES[profile] ?? null),
            label: labelled,
            label_chars: 5,
            class: { degraded: () => power.degraded.get() !== null },
            tooltip: {
                title: () => `Power profile: ${profile_title(power.profile.get() ?? '')}`,
                detail: () => {
                    const degraded = power.degraded.get();
                    return degraded ? held_back(degraded).toLowerCase() : null;
                },
                hints: { click: 'cycle', scroll: 'step' },
            },
        });
    },
});

/**
 * "Held back (lap detected)".
 *
 * @param {string} degraded the daemon's reason
 */
function held_back(degraded) {
    return `Held back (${degraded.replaceAll('-', ' ')})`;
}

/**
 * The profiles as `w.choices`, the current one lit; a click picks one. Hidden while there are
 * none. `bar.dropdowns.power_profiles`.
 *
 * @param {{ source?: PowerService }} [options] `source`: a service in place of `svc.power`
 */
export function profile_choices({ source } = {}) {
    const power = /** @type {PowerService} */ (service_of(source, 'power'));
    return w.choices(power.profile, power.profiles, {
        names: profile_title,
        icons: profile_icon,
        class: 'power_profiles',
        visible: () => power.profiles.get().length > 0,
        tooltip: () => {
            const degraded = /** @type {string | null} */ (power.degraded.get());
            return degraded ? held_back(degraded) : null;
        },
    });
}
