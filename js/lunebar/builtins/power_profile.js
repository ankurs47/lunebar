// `w.power_profile` (builtins.md): the CPU power profile as an icon and a short name. A click goes
// to the next profile, round from performance to saver; scrolling steps toward saver or
// performance and stops at the ends. Hidden without power-profiles-daemon. `profile_segments` is
// the picker the battery dropdown shows, and `bar.dropdowns.power_profiles` for a config's own.

import { is_plain_object } from '../config.js';
import { icon } from '../icons/icon.js';
import { svc } from '../svc.js';
import { row } from '../widgets/box.js';
import { button } from '../widgets/button.js';
import { each } from '../widgets/each.js';
import { icon as icon_widget } from '../widgets/icon.js';
import { label } from '../widgets/label.js';
import { boolean, fixed } from '../widgets/props.js';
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
        /** @type {Record<string, string>} */
        const shown = { ...NAMES, ...names };
        const profile = () => /** @type {string | null} */ (power.profile.get());
        // CSS gives the name the width of the longest, so switching doesn't move the bar.
        const name = () => shown[profile() ?? ''] ?? profile() ?? '';
        const classes = {
            'power-saver': () => profile() === 'power-saver',
            balanced: () => profile() === 'balanced',
            performance: () => profile() === 'performance',
            degraded: () => power.degraded.get() !== null,
        };
        const parts = [icon_widget(() => profile_icon(profile()))];
        if (labelled) parts.push(label(name, { class: 'name', xalign: 0 }));
        return {
            child: row(parts, { class: classes }),
            props: {
                visible: () => profile() !== null,
                tooltip: () => tooltip(profile(), power.degraded.get()),
                on_click: () => choose(power, next(power.profiles.peek(), power.profile.peek())),
                on_scroll: (/** @type {string} */ dir) =>
                    choose(power, stepped(power.profiles.peek(), power.profile.peek(), dir)),
            },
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
 * The profile after `current`, round from the last to the first.
 *
 * @param {string[]} profiles saver to performance
 * @param {string | null} current
 */
export function next(profiles, current) {
    if (profiles.length === 0) return null;
    return profiles[(profiles.indexOf(current ?? '') + 1) % profiles.length];
}

/**
 * The profile one scroll step from `current`: up and right toward performance, stopping at the
 * ends.
 *
 * @param {string[]} profiles
 * @param {string | null} current
 * @param {string} dir
 */
export function stepped(profiles, current, dir) {
    const at = profiles.indexOf(current ?? '');
    if (at < 0) return null;
    const step = dir === 'up' || dir === 'right' ? 1 : -1;
    return profiles[Math.min(Math.max(at + step, 0), profiles.length - 1)];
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
