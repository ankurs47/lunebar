// The program the engine runs: loads the user's init.js, else the built-in default (config.md),
// and drives Vala through the runtime with the result. Errors in the user's config are logged and
// fall back to the default; the error widget and the restart pre-check build on this (#18, #28).
import Gio from 'gi://Gio';
import Lunebar from 'gi://Lunebar';
import { bar_specs } from './bars.js';
import { ConfigError, style_options, theme_name, validate } from './config.js';
import { root } from './owner.js';
import { display_name } from './report.js';
import { bind } from './widgets/bind.js';

const DEFAULT_CONFIG = 'resource:///dev/lunebar/js/default/init.js';
// How long init.js's top-level awaits may take (config.md, "Validation and lunebar check").
const LOAD_TIMEOUT_S = 10;

const runtime = Lunebar.Runtime.get_default();
const config_dir = Gio.File.new_for_path(runtime.config_dir);

/**
 * @typedef {object} Configured
 * @property {Lunebar.BarSpec[]} specs
 * @property {unknown} theme a name, or a signal or function of one
 * @property {boolean} base_style
 */

/**
 * The bars and styles of the config at `uri`, ready for Vala; the default config's bars when it
 * has no `bars`.
 *
 * @param {string} uri
 * @returns {Promise<Configured>}
 */
async function configure(uri) {
    const name = display_name(uri);
    const config = await load_config(uri, name);
    const bars = config.bars ?? (await import(DEFAULT_CONFIG)).default.bars;
    try {
        return { ...style_options(config), specs: bar_specs(bars) };
    } catch (e) {
        if (!(e instanceof ConfigError)) throw e;
        throw new ConfigError(
            e.message
                .split('\n')
                .map((line) => `${name}: ${line}`)
                .join('\n'),
        );
    }
}

/**
 * The validated default export of the module at `uri`.
 *
 * @param {string} uri
 * @param {string} name `uri` as messages show it
 * @returns {Promise<import('./config.js').Config>}
 */
async function load_config(uri, name) {
    const module = await within(import(uri), `${name}: didn't finish loading`);
    if (!('default' in module)) throw new ConfigError(`${name}: no default export`);
    const config = await within(module.default, `${name}: its default export didn't resolve`);
    const errors = validate(config);
    if (errors.length > 0) throw new ConfigError(errors.map((e) => `${name}: ${e}`).join('\n'));
    return config;
}

/** @returns {Promise<Configured & { uri: string }>} the config that runs */
async function boot() {
    const user = config_dir.get_child('init.js');
    if (user.query_exists(null)) {
        try {
            return { uri: user.get_uri(), ...(await configure(user.get_uri())) };
        } catch (e) {
            log_config_error(e);
        }
    }
    return { uri: DEFAULT_CONFIG, ...(await configure(DEFAULT_CONFIG)) };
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
    let timer;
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
    const error = Lunebar.LogLevel.ERROR;
    if (e instanceof ConfigError) {
        for (const line of e.message.split('\n')) {
            Lunebar.Log.console(error, 'config', null, null, 0, line);
        }
    } else if (e instanceof Error) {
        // A module that failed to compile never resolves, so the runtime didn't see it load.
        if (e.fileName?.startsWith('file://')) {
            runtime.track_module(Gio.File.new_for_uri(e.fileName).get_path());
        }
        const file = e.fileName ? display_name(e.fileName) : null;
        const stack = e instanceof SyntaxError ? '' : `\n${e.stack ?? ''}`.trimEnd();
        Lunebar.Log.console(error, 'config', null, file, e.lineNumber ?? 0, `${e}${stack}`);
    } else {
        Lunebar.Log.console(error, 'config', null, null, 0, `init.js threw ${String(e)}`);
    }
}

boot().then(
    ({ uri, specs, theme, base_style }) => {
        Lunebar.Log.console(Lunebar.LogLevel.INFO, 'config', null, null, 0, `running ${uri}`);
        runtime.config_uri = uri;
        // A signal's later names reach Styles through the runtime; a bad one is logged and the
        // theme stays.
        bind(root, theme, (name) => (runtime.theme = theme_name(name)), 'theme');
        runtime.base_style = base_style;
        runtime.place_bars(specs);
    },
    (e) => {
        const message = e instanceof Error ? `${e}\n${e.stack ?? ''}`.trimEnd() : String(e);
        Lunebar.Log.console(
            Lunebar.LogLevel.ERROR,
            'config',
            null,
            null,
            0,
            `no config loaded, not even the default: ${message}`,
        );
    },
);
