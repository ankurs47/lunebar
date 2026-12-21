// The config's shape (config.md) and its validation.

import { a, ConfigError, did_you_mean, is_plain_object, read_only } from '../core/util.js';
import { Signal } from '../reactive/signal.js';
import { boolean, expect } from '../validate/checks.js';

export { a, ConfigError, did_you_mean, is_plain_object, read_only };

/**
 * @typedef {object} BarConfig One bar (config.md, "Bars"): where it goes, its size and its sections.
 * @property {unknown} [output] which outputs get this bar; every output by default
 * @property {'top' | 'bottom'} [position]
 * @property {number} [height] thickness in pixels; unset, the content's natural height
 * @property {'background' | 'bottom' | 'top' | 'overlay'} [layer]
 * @property {boolean} [exclusive] reserves the bar's space so windows don't cover it
 * @property {number | { top?: number, right?: number, bottom?: number, left?: number }} [margin]
 * @property {string} [namespace] layer-shell namespace, for compositor rules
 * @property {string | string[]} [class] extra CSS classes on the bar's window
 * @property {boolean} [hide_on_fullscreen]
 * @property {boolean} [blur]
 * @property {boolean} [errors] `false` leaves `w.errors` off this bar
 * @property {import('../widgets/runtime/blueprint.js').Child[]} [left]
 * @property {import('../widgets/runtime/blueprint.js').Child[]} [center]
 * @property {import('../widgets/runtime/blueprint.js').Child[]} [right]
 * @property {string[]} [collapse] widget names to drop, first first, when the sides crowd the centre
 */

/**
 * @typedef {object} Config The default export of `init.js` (config.md, "Top-level keys").
 * @property {Record<string, BarConfig>} [bars] bars by name
 * @property {string | import('../reactive/signal.js').Signal | (() => string)} [theme] a folder in themes/, else a built-in theme
 * @property {boolean} [base_style] `false` drops the shipped base stylesheet
 * @property {object} [icons] `{ style, names, apps }`
 * @property {string} [icon_theme]
 * @property {Record<string, object>} [services] service options by service name
 * @property {'debug' | 'info' | 'warn' | 'error' | Record<string, string>} [log_level]
 * @property {boolean} [notify_errors]
 */

/**
 * @typedef {{ [K in Exclude<keyof Config, 'bars'>]?: Config[K] | null }
 *     & { bars?: Record<string, { [K in keyof BarConfig]?: BarConfig[K] | null } | null> | null }} ConfigOverride
 *   A per-host file's default export, merged over the config (config.md, "Splitting files and
 *   per-host overrides"): any key, and any bar or bar key, may be `null` to remove it.
 */

const CONFIG_KEYS = [
    'bars',
    'theme',
    'base_style',
    'icons',
    'icon_theme',
    'services',
    'log_level',
    'notify_errors',
];

const BAR_KEYS = [
    'output',
    'position',
    'height',
    'layer',
    'exclusive',
    'margin',
    'namespace',
    'class',
    'hide_on_fullscreen',
    'blur',
    'errors',
    'left',
    'center',
    'right',
    'collapse',
];

/**
 * The problems with a config's structure, as `path: message` lines; empty when there are none.
 * This catches misspelt keys, which would otherwise do nothing; values are checked by the code
 * that uses them.
 *
 * @param {unknown} config the default export of `init.js`, awaited
 * @returns {string[]}
 */
export function validate(config) {
    if (!is_plain_object(config)) {
        return [`the default export: expected an object, got ${a(config)}`];
    }
    const errors = unknown_keys(config, CONFIG_KEYS, '');
    if (config.bars === undefined) return errors;
    if (!is_plain_object(config.bars)) {
        return [...errors, `bars: expected an object of bars by name, got ${a(config.bars)}`];
    }
    for (const [name, spec] of Object.entries(config.bars)) {
        if (is_plain_object(spec)) errors.push(...unknown_keys(spec, BAR_KEYS, `bars.${name}.`));
        else errors.push(`bars.${name}: expected an object, got ${a(spec)}`);
    }
    return errors;
}

/**
 * The config's `theme` and `base_style` with their defaults. A theme given as a signal or a
 * function is passed on, its names checked as they come. Throws a ConfigError for a bad value.
 *
 * @param {Config} config validated by `validate`
 * @returns {{ theme: unknown, base_style: boolean }}
 */
export function style_options(config) {
    const theme = config.theme ?? 'default';
    if (!(theme instanceof Signal) && typeof theme !== 'function') theme_name(theme);
    const base_style = /** @type {boolean} */ (
        expect(boolean, config.base_style ?? true, 'base_style')
    );
    return { theme, base_style };
}

/**
 * Whether a failed edit sends a desktop notification while this config runs (diagnostics.md).
 *
 * @param {Config} config
 * @returns {boolean}
 */
export function notify_errors(config) {
    return /** @type {boolean} */ (expect(boolean, config.notify_errors ?? true, 'notify_errors'));
}

/** @type {import('../validate/checks.js').Check} a folder name under `themes/`: no slashes or leading dot */
const theme_folder = (v) =>
    typeof v === 'string' && /^[\w-][\w.-]*$/.test(v) ? null : 'the name of a folder in themes/';

/**
 * `value` if it names a theme.
 *
 * @param {unknown} value
 * @returns {string}
 */
export function theme_name(value) {
    return /** @type {string} */ (expect(theme_folder, value, 'theme'));
}

/**
 * @param {Record<string, unknown>} object
 * @param {string[]} known
 * @param {string} prefix the path to `object`, ending in a dot
 */
export function unknown_keys(object, known, prefix) {
    return Object.keys(object)
        .filter((key) => !known.includes(key))
        .map((key) => `${prefix}${key}: unknown key${did_you_mean(key, known)}`);
}
