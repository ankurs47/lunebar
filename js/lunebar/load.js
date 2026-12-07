// Loading a config (config.md): its module, its validated default export, and the bars, styles and
// service options it gives. boot.js runs what this loads; `lunebar check` (check_main.js) only
// loads it.
import { bar_specs } from './bars.js';
import { ConfigError, is_plain_object, style_options, validate } from './config.js';
import { host } from './host.js';
import { configure_icons } from './icons/settings.js';
import { display_name } from './paths.js';
import { location } from './report.js';

export const DEFAULT_CONFIG = 'lunebar:/default/init.js';
// How long init.js's top-level awaits may take (config.md, "Validation and lunebar check").
const LOAD_TIMEOUT_S = 10;

/**
 * @typedef {object} Configured
 * @property {import('./bars.js').BarSpec[]} specs
 * @property {unknown} theme a name, or a signal or function of one
 * @property {boolean} base_style
 */

/**
 * The bars and styles of the config at `name`; the default config's bars when it has no `bars`.
 *
 * @param {string} name a module name
 * @returns {Promise<Configured>}
 */
export async function configure(name) {
    const shown = name === DEFAULT_CONFIG ? 'the default config' : 'init.js';
    const config = await load_config(name, shown);
    const bars = config.bars ?? (await import(DEFAULT_CONFIG)).default.bars;
    try {
        configure_icons(config.icons);
        const configured = { ...style_options(config), specs: bar_specs(bars) };
        // Last: the services are the process's, so a config failing above leaves them alone.
        configure_services(config.services);
        return configured;
    } catch (e) {
        if (!(e instanceof ConfigError)) throw e;
        throw new ConfigError(
            e.message
                .split('\n')
                .map((line) => `${shown}: ${line}`)
                .join('\n'),
        );
    }
}

/**
 * Hands each service its options (services.md, "Options"); the service checks them.
 *
 * @param {Record<string, object> | undefined} services
 */
function configure_services(services = {}) {
    if (!is_plain_object(services)) throw new ConfigError('services: an object of services');
    for (const [name, options] of Object.entries(services)) {
        try {
            host.service_configure(name, options);
        } catch (e) {
            throw new ConfigError(e instanceof Error ? e.message : String(e));
        }
    }
}

/**
 * The validated default export of the module `name`.
 *
 * @param {string} name
 * @param {string} shown `name` as messages show it
 * @returns {Promise<import('./config.js').Config>}
 */
async function load_config(name, shown) {
    const module = await within(import(name), `${shown}: didn't finish loading`);
    if (!('default' in module)) throw new ConfigError(`${shown}: no default export`);
    const config = await within(module.default, `${shown}: its default export didn't resolve`);
    const errors = validate(config);
    if (errors.length > 0) throw new ConfigError(errors.map((e) => `${shown}: ${e}`).join('\n'));
    return config;
}

/**
 * `promise`, or a rejection with `message` after the load timeout.
 *
 * @template T
 * @param {Promise<T> | T} promise
 * @param {string} message
 * @returns {Promise<T>}
 */
function within(promise, message) {
    /** @type {number | undefined} */
    let timer;
    /** @type {Promise<never>} */
    const timeout = new Promise((_, reject) => {
        timer = setTimeout(
            () => reject(new ConfigError(`${message} within ${LOAD_TIMEOUT_S} s`)),
            LOAD_TIMEOUT_S * 1000,
        );
    });
    return Promise.race([promise, timeout]).finally(() => clearTimeout(timer));
}

/**
 * @typedef {object} LoadError
 * @property {string | null} file the module at fault, when known
 * @property {number} line
 * @property {string} message
 */

/**
 * An error from loading a config as one entry per problem: a ConfigError's lines, or a thrown
 * error at its file and line, with its stack unless it's a syntax error.
 *
 * @param {unknown} e
 * @returns {LoadError[]}
 */
export function load_errors(e) {
    if (e instanceof ConfigError) {
        return e.message.split('\n').map((message) => ({ file: null, line: 0, message }));
    }
    const { file, line } = location(e);
    // A module that failed to compile never loaded, so the loader didn't record it.
    if (file?.startsWith('/')) host.track_module(file);
    const stack =
        e instanceof Error && !(e instanceof SyntaxError) ? `\n${e.stack ?? ''}`.trimEnd() : '';
    const text = e instanceof Error ? `${e.name}: ${e.message}` : `init.js threw ${String(e)}`;
    return [{ file, line, message: `${text}${stack}` }];
}

/**
 * `e` as `lunebar check` and `lunebar msg reload` print it: `file:line: message` lines.
 *
 * @param {unknown} e
 * @returns {string}
 */
export function load_error_text(e) {
    return load_errors(e)
        .map(({ file, line, message }) =>
            file ? `${display_name(file)}:${line}: ${message}` : message,
        )
        .join('\n');
}
