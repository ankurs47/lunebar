// The JS layer config code imports as 'lunebar' (api.md): named exports, so a file imports what it
// uses (`import { w, svc, state } from 'lunebar'`), or all of it (`import * as bar from 'lunebar'`).
// Later issues add the rest of the API here.
import './console.js';
import { argument, argument_error, check_options, computation } from './arguments.js';
import { AsyncDerive } from './async_derive.js';
import { any, duration, string } from './checks.js';
import { host } from './host.js';
import { info, resolve } from './paths.js';
import { Derive, PENDING, State } from './signal.js';
import { is_generator_function } from './task.js';
import { add_builtins } from './widgets/index.js';
import { call_site } from './widgets/site.js';

export { action } from './action.js';
export { apps } from './apps.js';
export { arming } from './arming.js';
export { caps } from './caps.js';
export { check } from './check.js';
export { all, race } from './concurrent.js';
export { service } from './custom_service.js';
export { dbus } from './dbus.js';
export { dropdown } from './dropdowns.js';
export { effect } from './effect.js';
export { ExecError, exec } from './exec.js';
export { follow } from './follow.js';
export * as format from './format.js';
export { AbortError, PickError } from './host.js';
export * as http from './http.js';
export { HttpError } from './http.js';
export { icon } from './icons/icon.js';
export * as ipc from './ipc.js';
export { levels } from './levels.js';
export { on_cleanup } from './owner.js';
export { poll } from './poll.js';
export * from './public_types.js';
export { read } from './read.js';
export { secret } from './secret.js';
export { family, history, source } from './source.js';
export { process, socket, spawn } from './streams.js';
export { svc } from './svc.js';
export { after, every, sleep } from './time.js';
export { tone } from './tone.js';
export * as watch from './watch.js';
export { fields } from './widgets/fields.js';
export { w } from './widgets/index.js';
export { ws } from './ws.js';

/**
 * @typedef {import('./config.js').Config} Config The default export of `init.js`: its bars, theme
 *   and the other top-level keys.
 */
/**
 * @typedef {import('./config.js').BarConfig} BarConfig One bar's options: where it goes, its size
 *   and its sections.
 */
/**
 * @typedef {import('./config.js').ConfigOverride} ConfigOverride A per-host file's default export,
 *   merged over the config; a key set to `null` removes it.
 */
/**
 * @template [T=unknown]
 * @typedef {import('./checks.js').Check<T>} Check A `w.define` check,
 *   `(value) => null | 'what was expected'`; `T`, what passes, types the option it checks.
 */

/** Lunebar's version, such as `'0.1.0'`. */
export const version = info.version;

/** The machine's host name, for per-host files: `` try_import(`hosts/${hostname}.js`) ``. */
export const hostname = info.hostname;

/**
 * The environment the bar was started with, read once: `` env.XDG_RUNTIME_DIR ``; a variable that
 * isn't set is `undefined`.
 *
 * @type {Readonly<Record<string, string | undefined>>}
 */
export const env = Object.freeze(info.env);

/** The config folder: `--config`, else `$XDG_CONFIG_HOME/lunebar`. */
export const config_dir = info.config_dir;

/**
 * Imports `path`, resolved against the config folder (not the calling file), or returns `null`
 * when the file doesn't exist. Any other failure, such as a syntax error in the file, rejects. The
 * path is watched even while the file is missing, so creating it later reloads the config.
 *
 * @param {string} path relative to the config folder, or absolute
 * @returns {Promise<Record<string, any> | null>} the module's namespace object
 */
export function try_import(path) {
    // Checked here: in an `async` function it would reject rather than throw.
    return import_if_there(resolve(config_dir, argument('bar.try_import', string, path)));
}

/**
 * @param {string} file
 * @returns {Promise<Record<string, any> | null>}
 */
async function import_if_there(file) {
    host.track_module(file);
    if (!host.file_exists(file)) return null;
    return import(file);
}

/**
 * A writable signal; without `init`, pending until its first set.
 *
 * @template T
 * @param {T} [init]
 * @returns {State<T>}
 */
export function state(init) {
    return new State(
        init === undefined ? /** @type {T} */ (/** @type {unknown} */ (PENDING)) : init,
    );
}

/**
 * A read-only signal computed from others, cached; it notifies only when its result changes. With
 * a generator function, an async derive: what the generator returns, re-run as its reads before
 * the first `yield` change, with `error`, `updated` and `refresh()` (api.md, "Async derives").
 *
 * @template T
 * @overload
 * @param {() => Generator<unknown, T, any>} fn
 * @param {{ init?: T, linger?: number | string }} [opts]
 * @returns {AsyncDerive<T>}
 */
/**
 * @template T
 * @overload
 * @param {() => T} fn
 * @returns {Derive<T>}
 */
/**
 * @param {Function} fn
 * @param {object} [opts]
 * @returns {Derive | AsyncDerive}
 */
export function derive(fn, opts) {
    if (is_generator_function(fn)) {
        return new AsyncDerive(fn, check_options('bar.derive', DERIVE_OPTIONS, opts ?? {}));
    }
    if (opts !== undefined) {
        throw argument_error('bar.derive', 'options are for a generator function (function*)');
    }
    // Checked: a computation returns its value.
    return new Derive(
        argument('bar.derive', computation, /** @type {() => unknown} */ (fn)),
        call_site(),
    );
}

const DERIVE_OPTIONS = { init: any, linger: duration };

// Last: the built-ins are written in the API above, and use it as they load (modules run in the
// order they're imported).
import * as builtins from './builtins/all.js';

export { dropdowns } from './builtin_dropdowns.js';

add_builtins(builtins);
