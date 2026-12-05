// The config's `icons` key (icons.md, "Overrides and styles"), checked once per runtime before the
// bars are built, and read whenever an icon reference is resolved.
import { a, ConfigError, is_plain_object } from '../config.js';

/**
 * An `icons.names` entry: a theme icon name, a file path, or a glyph with what to show without a
 * font that has it.
 *
 * @typedef {string | { glyph: number, fallback?: unknown }} NameOverride
 *
 * @typedef {object} IconSettings
 * @property {'svg' | 'glyph'} style
 * @property {Readonly<Record<string, NameOverride>>} names
 * @property {Readonly<Record<string, string>> | ((app_id: string) => string | null)} apps object
 *   keys are lower case
 */

/** @type {IconSettings} */
let settings = { style: 'svg', names: {}, apps: {} };

/** The settings in force. */
export function icon_settings() {
    return settings;
}

/**
 * Whether `n` is a Unicode scalar value, so a character can be drawn for it.
 *
 * @param {unknown} n
 * @returns {n is number}
 */
export function is_codepoint(n) {
    return (
        Number.isInteger(n) &&
        Number(n) > 0 &&
        Number(n) <= 0x10ffff &&
        !(Number(n) >= 0xd800 && Number(n) <= 0xdfff)
    );
}

/**
 * Checks the config's `icons` and puts it in force. Throws a ConfigError for a bad value.
 *
 * @param {unknown} icons
 */
export function configure_icons(icons = {}) {
    if (!is_plain_object(icons))
        throw new ConfigError(`icons: expected an object, got ${a(icons)}`);
    for (const key of Object.keys(icons)) {
        if (!['style', 'names', 'apps'].includes(key)) {
            throw new ConfigError(`icons.${key}: unknown key; icons takes style, names and apps`);
        }
    }
    settings = Object.freeze({
        style: style(icons.style ?? 'svg'),
        names: Object.freeze(names(icons.names ?? {})),
        apps: apps(icons.apps ?? {}),
    });
}

/**
 * @param {unknown} v
 * @returns {'svg' | 'glyph'}
 */
function style(v) {
    if (v === 'svg' || v === 'glyph') return v;
    throw new ConfigError(`icons.style: expected 'svg' or 'glyph', got ${a(v)}`);
}

/**
 * @param {unknown} v
 * @returns {Record<string, NameOverride>}
 */
function names(v) {
    if (!is_plain_object(v)) {
        throw new ConfigError(`icons.names: expected an object of icons by name, got ${a(v)}`);
    }
    for (const [name, entry] of Object.entries(v)) {
        const glyph = is_plain_object(entry) && is_codepoint(entry.glyph);
        if (!(typeof entry === 'string' && entry !== '') && !glyph) {
            throw new ConfigError(
                `icons.names.${name}: expected an icon name, a path or { glyph, fallback }, got ${a(entry)}`,
            );
        }
    }
    return /** @type {Record<string, NameOverride>} */ (v);
}

/**
 * @param {unknown} v
 * @returns {IconSettings['apps']}
 */
function apps(v) {
    if (typeof v === 'function') return /** @type {(app_id: string) => string | null} */ (v);
    if (!is_plain_object(v)) {
        throw new ConfigError(`icons.apps: expected an object or a function, got ${a(v)}`);
    }
    /** @type {Record<string, string>} */
    const lowered = {};
    for (const [app_id, name] of Object.entries(v)) {
        if (typeof name !== 'string' || name === '') {
            throw new ConfigError(`icons.apps['${app_id}']: expected an icon name, got ${a(name)}`);
        }
        lowered[app_id.toLowerCase()] = name;
    }
    return Object.freeze(lowered);
}
