// The core public JS API (api.md), without the built-in widgets or built-in dropdowns.
// `js/builtins/` imports strictly from here (breaking the `index -> builtins -> index` cycle), and
// `index.js` re-exports everything here plus `builtins` and `dropdowns`.
import './core/console.js';
import { host } from './core/host.js';
import { info, resolve } from './core/paths.js';
import { call_site } from './core/site.js';
import { set_focused_output } from './helpers/dropdowns.js';
import { AsyncDerive } from './reactive/async_derive.js';
import { Derive, PENDING, State } from './reactive/signal.js';
import { is_generator_function } from './reactive/task.js';
import { svc } from './services/svc.js';
import { argument, argument_error, check_options, computation } from './validate/arguments.js';
import { any, duration, string } from './validate/checks.js';

export { AbortError, PickError } from './core/host.js';
export { action } from './helpers/action.js';
export { arming } from './helpers/arming.js';
export { dropdown } from './helpers/dropdowns.js';
export * as format from './helpers/format.js';
export { levels } from './helpers/levels.js';
export { tone } from './helpers/tone.js';
export { icon } from './icons/icon.js';
export { apps } from './io/apps.js';
export { caps } from './io/caps.js';
export { dbus } from './io/dbus.js';
export { ExecError, exec } from './io/exec.js';
export * as http from './io/http.js';
export { HttpError } from './io/http.js';
export * as ipc from './io/ipc.js';
export { read } from './io/read.js';
export { secret } from './io/secret.js';
export { process, socket, spawn } from './io/streams.js';
export * as watch from './io/watch.js';
export { ws } from './io/ws.js';
export * from './public_types.js';
export { all, race } from './reactive/concurrent.js';
export { effect } from './reactive/effect.js';
export { follow } from './reactive/follow.js';
export { on_cleanup } from './reactive/owner.js';
export { poll } from './reactive/poll.js';
export { family, history, source } from './reactive/source.js';
export { after, every, sleep } from './reactive/time.js';
export { service } from './services/custom.js';
export { svc } from './services/svc.js';
export { check } from './validate/check.js';
export { w } from './widgets/index.js';
export { fields } from './widgets/runtime/fields.js';

// Wire focused-output lookup lazily without `helpers/dropdowns.js` importing `services/svc.js`.
set_focused_output(() => svc.compositor.focused_workspace.peek()?.output.peek() ?? null);

/**
 * @typedef {import('./runtime/config.js').Config} Config The default export of `init.js`: its
 *   bars, theme and the other top-level keys.
 */
/**
 * @typedef {import('./runtime/config.js').BarConfig} BarConfig One bar's options: where it goes,
 *   its size and its sections.
 */
/**
 * @typedef {import('./runtime/config.js').ConfigOverride} ConfigOverride A per-host file's default
 *   export, merged over the config; a key set to `null` removes it.
 */
/**
 * @template [T=unknown]
 * @typedef {import('./validate/checks.js').Check<T>} Check A `w.define` check,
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
