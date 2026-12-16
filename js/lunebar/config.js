// The config's shape (config.md) and its validation.
import { boolean, expect } from './checks.js';
import { Signal } from './signal.js';

/** An error in the config, reported as `file: message` with no stack. */
export class ConfigError extends Error {}

/**
 * One bar (config.md, "Bars"). Widget and output types come with #25 and #21's JS side.
 *
 * @typedef {object} BarConfig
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
 * @property {import('./widgets/blueprint.js').Child[]} [left]
 * @property {import('./widgets/blueprint.js').Child[]} [center]
 * @property {import('./widgets/blueprint.js').Child[]} [right]
 * @property {string[]} [collapse] widget names to drop, first first, when the sides crowd the centre
 */

/**
 * The default export of `init.js` (config.md, "Top-level keys").
 *
 * @typedef {object} Config
 * @property {Record<string, BarConfig>} [bars] bars by name
 * @property {string | import('./signal.js').Signal | (() => string)} [theme] a folder in themes/, else a built-in theme
 * @property {boolean} [base_style] `false` drops the shipped base stylesheet
 * @property {object} [icons] `{ style, names, apps }`
 * @property {string} [icon_theme]
 * @property {Record<string, object>} [services] service options by service name
 * @property {'debug' | 'info' | 'warn' | 'error' | Record<string, string>} [log_level]
 * @property {boolean} [notify_errors]
 */

/**
 * A per-host file's default export, merged over the config (config.md, "Splitting files and
 * per-host overrides"): any key, and any bar or bar key, may be `null` to remove it.
 *
 * @typedef {{ [K in Exclude<keyof Config, 'bars'>]?: Config[K] | null }
 *     & { bars?: Record<string, { [K in keyof BarConfig]?: BarConfig[K] | null } | null> | null }} ConfigOverride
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

/** @type {import('./checks.js').Check} a folder name under `themes/`: no slashes or leading dot */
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

/**
 * A read-only view of `target` that hands any other name to `get` (which may throw, with
 * `did_you_mean`). Symbols, `then` and `toJSON` pass by, so awaiting it, JSON and the console work.
 *
 * @param {object} target
 * @param {(name: string) => unknown} get
 */
export function read_only(target, get) {
    return new Proxy(target, {
        get(t, name, receiver) {
            if (typeof name === 'symbol' || name in t) return Reflect.get(t, name, receiver);
            return name === 'then' || name === 'toJSON' ? undefined : get(name);
        },
        set: () => false,
        defineProperty: () => false,
    });
}

/**
 * ` (did you mean 'x'?)` for the candidate a typo most likely meant; empty if none is close.
 *
 * @param {string} word
 * @param {string[]} candidates
 */
export function did_you_mean(word, candidates) {
    const near = closest(word, candidates);
    return near === null ? '' : ` (did you mean '${near}'?)`;
}

/**
 * The candidate a typo most likely meant, or null if none is close.
 *
 * @param {string} word
 * @param {string[]} candidates
 */
function closest(word, candidates) {
    const limit = Math.max(1, Math.floor(word.length / 3));
    let best = null;
    let best_distance = limit + 1;
    for (const candidate of candidates) {
        const d = distance(word, candidate);
        if (d < best_distance) [best, best_distance] = [candidate, d];
    }
    return best;
}

/**
 * Edit distance, counting a swap of neighbours as one edit (`positon` for `position`).
 *
 * @param {string} s
 * @param {string} t
 */
function distance(s, t) {
    const d = Array.from({ length: s.length + 1 }, (_, i) => [i, ...Array(t.length).fill(0)]);
    for (let j = 1; j <= t.length; j++) d[0][j] = j;
    for (let i = 1; i <= s.length; i++) {
        for (let j = 1; j <= t.length; j++) {
            const cost = s[i - 1] === t[j - 1] ? 0 : 1;
            d[i][j] = Math.min(d[i - 1][j] + 1, d[i][j - 1] + 1, d[i - 1][j - 1] + cost);
            if (i > 1 && j > 1 && s[i - 1] === t[j - 2] && s[i - 2] === t[j - 1]) {
                d[i][j] = Math.min(d[i][j], d[i - 2][j - 2] + 1);
            }
        }
    }
    return d[s.length][t.length];
}

/**
 * Whether `value` is an object literal (or `Object.create(null)`), not an array, class instance
 * or widget.
 *
 * @param {unknown} value
 * @returns {value is Record<string, any>}
 */
export function is_plain_object(value) {
    if (typeof value !== 'object' || value === null) return false;
    const proto = Object.getPrototypeOf(value);
    return proto === Object.prototype || proto === null;
}

/**
 * What a value is, for messages: `a string`, `an array`, `null`.
 *
 * @param {unknown} value
 */
export function a(value) {
    if (value === null) return 'null';
    if (Array.isArray(value)) return 'an array';
    const type = typeof value;
    return /^[aeiou]/.test(type) ? `an ${type}` : `a ${type}`;
}
