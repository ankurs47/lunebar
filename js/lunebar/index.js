// The JS layer config code imports as 'lunebar' (api.md): named exports, so a file imports what it
// uses (`import { w, svc, state } from 'lunebar'`), or all of it (`import * as bar from 'lunebar'`).
// Later issues add reactivity (#24), widgets (#25) and the rest of the API here.
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import Lunebar from 'gi://Lunebar';

/** @typedef {import('./config.js').Config} Config */
/** @typedef {import('./config.js').BarConfig} BarConfig */

const runtime = Lunebar.Runtime.get_default();

/** Lunebar's version, such as `'0.1.0'`. */
export const version = Lunebar.VERSION;

/** The machine's host name, for per-host files: `` try_import(`hosts/${hostname}.js`) ``. */
export const hostname = GLib.get_host_name();

/** The config folder: `--config`, else `$XDG_CONFIG_HOME/lunebar`. */
export const config_dir = runtime.config_dir;

/**
 * Imports `path`, resolved against the config folder (not the calling file), or returns `null`
 * when the file doesn't exist. Any other failure, such as a syntax error in the file, rejects. The
 * path is watched even while the file is missing, so creating it later restarts the bar.
 *
 * @param {string} path relative to the config folder, or absolute
 * @returns {Promise<Record<string, any> | null>} the module's namespace object
 */
export async function try_import(path) {
    const file = Gio.File.new_for_path(config_dir).resolve_relative_path(path);
    runtime.track_module(file.get_path());
    if (!file.query_exists(null)) return null;
    return import(file.get_uri());
}
