// `bar.icon` (icons.md): icon references by name, the level helpers, app icons and glyphs. A
// reference is resolved when a widget shows it, so the config's `icons` settings, which are read
// after init.js has run, apply wherever the reference was taken. An unknown name is an error then.

import { host } from '../core/host.js';
import { did_you_mean, read_only } from '../core/util.js';
import { argument, check_options } from '../validate/arguments.js';
import { boolean, string } from '../validate/checks.js';
import { CODEPOINTS } from './codepoints.js';
import { icon_settings, is_codepoint } from './settings.js';

/** @type {import('../validate/checks.js').Check} */
const app_id_check = (v) => (string(v) ? "an app id, such as 'firefox'" : null);

/** @type {import('../validate/checks.js').Check} */
const codepoint_check = (v) => (is_codepoint(v) ? null : 'a codepoint, such as 0xf0e0');

/** An icon reference: what `bar.icon` hands out, accepted wherever an icon is. */
export class IconRef {
    // biome-ignore lint/correctness/noUnusedPrivateClassMembers: in types/lunebar.d.ts, where every other member is stripped, it keeps the type nominal
    #brand = true;
    /** @internal @type {'named' | 'app' | 'glyph'} */
    kind;
    /** @internal @type {string | number} */
    value;
    /** @internal @type {unknown} */
    fallback;

    /**
     * @internal
     * @param {'named' | 'app' | 'glyph'} kind
     * @param {string | number} value the name, app id or codepoint
     * @param {unknown} [fallback] a glyph's fallback: a reference, a theme name or null
     */
    constructor(kind, value, fallback = null) {
        this.kind = kind;
        this.value = value;
        this.fallback = fallback;
        Object.freeze(this);
    }
}

/**
 * What `show_icon` takes: a theme name, a file, a glyph's codepoint, an app id, or nothing.
 *
 * @typedef {{ kind: 'none', value: null } | { kind: 'theme' | 'file' | 'app', value: string }
 *   | { kind: 'glyph', value: number }} Resolved
 */

/** @type {Resolved} */
const NONE = { kind: 'none', value: null };

/**
 * `icon` as `show_icon` takes it.
 *
 * @param {unknown} icon an IconRef, a theme icon name, or null
 * @returns {Resolved}
 */
export function resolve(icon) {
    if (icon instanceof IconRef) {
        if (icon.kind === 'named') return resolve_named(String(icon.value));
        if (icon.kind === 'app') return resolve_app(String(icon.value));
        return resolve_glyph(Number(icon.value), icon.fallback);
    }
    if (typeof icon === 'string' && icon !== '') return theme_or_file(icon);
    return NONE;
}

/**
 * A `bar.icon` name: its `icons.names` override, else its glyph in the glyph style, else the
 * embedded SVG.
 *
 * @param {string} name
 * @returns {Resolved}
 */
function resolve_named(name) {
    const { style, names } = icon_settings();
    const override = Object.hasOwn(names, name) ? names[name] : undefined;
    if (typeof override === 'string') return theme_or_file(override);
    if (override) {
        // Without a fallback, a built-in name falls back to its SVG; an added name to nothing.
        const svg = Object.hasOwn(CODEPOINTS, name) ? embedded(name).value : null;
        return resolve_glyph(override.glyph, override.fallback ?? svg);
    }
    if (!Object.hasOwn(CODEPOINTS, name)) {
        const known = [...Object.keys(CODEPOINTS), ...Object.keys(names)];
        throw new Error(`bar.icon.${name}: unknown icon${did_you_mean(name, known)}`);
    }
    const codepoint = CODEPOINTS[/** @type {keyof typeof CODEPOINTS} */ (name)];
    if (style === 'glyph' && host.glyph_covered(codepoint))
        return { kind: 'glyph', value: codepoint };
    return embedded(name);
}

/**
 * The embedded icon `name`, as the theme name it's registered under.
 *
 * @param {string} name
 * @returns {Resolved}
 */
function embedded(name) {
    return { kind: 'theme', value: `lunebar-${name}-symbolic` };
}

/**
 * @param {number} codepoint
 * @param {unknown} fallback
 * @returns {Resolved}
 */
function resolve_glyph(codepoint, fallback) {
    if (host.glyph_covered(codepoint)) return { kind: 'glyph', value: codepoint };
    return resolve(fallback);
}

/**
 * An app's icon: its `icons.apps` override, else the host's desktop-entry lookup.
 *
 * @param {string} app_id
 * @returns {Resolved}
 */
function resolve_app(app_id) {
    const { apps } = icon_settings();
    const name = typeof apps === 'function' ? apps(app_id) : apps[app_id.toLowerCase()];
    if (typeof name === 'string' && name !== '') return theme_or_file(name);
    return { kind: 'app', value: app_id };
}

/**
 * A path when it has a slash, else a theme icon name.
 *
 * @param {string} name
 * @returns {Resolved}
 */
function theme_or_file(name) {
    return { kind: name.includes('/') ? 'file' : 'theme', value: name };
}

/**
 * The name of a level's step: `steps[i]` for `percent` split evenly across them.
 *
 * @param {number} percent 0 to 100
 * @param {string[]} steps lowest first
 */
function step(percent, steps) {
    const i = Math.floor((Math.min(Math.max(percent, 0), 100) / 100) * steps.length);
    return steps[Math.min(i, steps.length - 1)];
}

/** @type {Map<string, IconRef>} */
const named = new Map();

/**
 * The reference for `name`, one per name.
 *
 * @param {string} name
 */
function ref(name) {
    let r = named.get(name);
    if (!r) {
        r = new IconRef('named', name);
        named.set(name, r);
    }
    return r;
}

const helpers = Object.freeze({
    /**
     * The battery icon for `percent`, in steps of ten.
     *
     * @param {number | null} percent `null` without a battery
     * @param {{ charging?: boolean }} [opts]
     */
    battery(percent, opts = {}) {
        const { charging = false } = check_options('bar.icon.battery', { charging: boolean }, opts);
        if (percent == null) return ref('battery_unknown');
        if (!charging && percent < 5) return ref('battery_alert');
        const tens = Math.min(Math.max(Math.round(percent / 10), 1), 10) * 10;
        return ref(charging ? `battery_charging_${tens}` : `battery_${tens}`);
    },
    /**
     * @param {number | null} level percent
     * @param {boolean} [muted]
     */
    volume(level, muted = false) {
        if (muted || level == null || level <= 0) return ref('volume_muted');
        return ref(step(level, ['volume_low', 'volume_medium', 'volume_high']));
    },
    /**
     * The Wi-Fi signal for `strength`; with `lock`, the same bars with a lock drawn in (a VPN up).
     *
     * @param {number | null} strength percent; `null` when there's no Wi-Fi
     * @param {{ lock?: boolean }} [opts]
     */
    wifi(strength, opts = {}) {
        const { lock = false } = check_options('bar.icon.wifi', { lock: boolean }, opts);
        if (strength == null) return ref('wifi_off');
        const suffix = lock ? '_lock' : '';
        return ref(
            step(
                strength,
                [0, 1, 2, 3, 4].map((n) => `wifi_strength_${n}${suffix}`),
            ),
        );
    },
    /** @param {number | null} level percent */
    brightness(level) {
        if (level == null) return ref('brightness_medium');
        return ref(step(level, ['brightness_low', 'brightness_medium', 'brightness_high']));
    },
    /**
     * The installed app's icon, found from its `app_id` (icons.md, "Resolving").
     *
     * @param {string} app_id
     */
    app(app_id) {
        return new IconRef('app', argument('bar.icon.app', app_id_check, app_id));
    },
    /**
     * A Nerd Font glyph, or `fallback` where no installed font has it.
     *
     * @param {number} codepoint
     * @param {unknown} [fallback] a reference or theme name; nothing by default
     */
    glyph(codepoint, fallback = null) {
        argument('bar.icon.glyph', codepoint_check, codepoint, 'the codepoint');
        return new IconRef('glyph', codepoint, fallback);
    },
});

/**
 * @typedef {{ readonly [name in keyof typeof CODEPOINTS]: IconRef }
 *   & { readonly [name: string]: IconRef } & typeof helpers} Icons
 */

/** `bar.icon`: `bar.icon.cpu`, `bar.icon.battery(54)`, `bar.icon.app('firefox')`, ... */
export const icon = /** @type {Icons} */ (
    // A Proxy's type is its target's; the getter hands out a reference for any other name.
    /** @type {unknown} */ (read_only(helpers, ref))
);
