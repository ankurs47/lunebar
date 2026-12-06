// The program a runtime runs: loads the user's init.js, else the built-in default (config.md), and
// hands the host the result: the bars (`BarProvider`) and the styles (`host.set_styles`). At
// startup, errors in the user's config are logged and the default runs; on a reload, the host keeps
// the previous runtime when this one fails (architecture.md, "Reload and errors").
import { BarProvider, bar_specs } from './bars.js';
import { ConfigError, is_plain_object, style_options, theme_name, validate } from './config.js';
import { host } from './host.js';
import { configure_icons } from './icons/settings.js';
import { root } from './owner.js';
import { info } from './paths.js';
import { location, log_config } from './report.js';
import { bind } from './widgets/bind.js';

const DEFAULT_CONFIG = 'lunebar:/default/init.js';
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
async function configure(name) {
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
 * The config that runs: the user's, or the default when it's missing or fails. A reload offers
 * no fallback: the host keeps the running config instead.
 *
 * @returns {Promise<Configured & { name: string }>}
 */
async function boot() {
    const user = `${info.config_dir}/init.js`;
    if (host.file_exists(user)) {
        try {
            return { name: user, ...(await configure(user)) };
        } catch (e) {
            log_config_error(e);
            if (host.is_reload()) throw e;
        }
    }
    return { name: DEFAULT_CONFIG, ...(await configure(DEFAULT_CONFIG)) };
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
 * Logs an error from the user's config at its file and line, as `lunebar check` prints it.
 *
 * @param {unknown} e
 */
function log_config_error(e) {
    if (e instanceof ConfigError) {
        for (const line of e.message.split('\n')) log_config('error', null, 0, line);
        return;
    }
    const { file, line } = location(e);
    // A module that failed to compile never loaded, so the loader didn't record it.
    if (file?.startsWith('/')) host.track_module(file);
    const stack =
        e instanceof Error && !(e instanceof SyntaxError) ? `\n${e.stack ?? ''}`.trimEnd() : '';
    const text = e instanceof Error ? `${e.name}: ${e.message}` : `init.js threw ${String(e)}`;
    log_config('error', file, line, `${text}${stack}`);
}

boot().then(
    ({ name, specs, theme, base_style }) => {
        log_config('info', null, 0, `running ${name}`);
        // A signal's later names reach the host too; a bad one is logged and the theme stays.
        bind(root, theme, (t) => host.set_styles({ theme: theme_name(t), base_style }), 'theme');
        new BarProvider(specs).start();
        host.config_loaded(name);
    },
    (e) => {
        const message =
            e instanceof Error ? `${e.name}: ${e.message}\n${e.stack ?? ''}`.trimEnd() : String(e);
        log_config('error', null, 0, `no config loaded: ${message}`);
        host.config_failed(message);
    },
);
