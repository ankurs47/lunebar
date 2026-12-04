// The JS layer config code imports as `lunebar`: `import bar from 'lunebar'` (api.md). Later
// issues add reactivity (#24), widgets (#25) and the rest of the API to `bar`.
import GLib from 'gi://GLib';
import Lunebar from 'gi://Lunebar';
import { config_dir, try_import } from './modules.js';

/** @typedef {import('./config.js').Config} Config */
/** @typedef {import('./config.js').BarConfig} BarConfig */

/** Lunebar's API for config code. */
const bar = Object.freeze({
    /** Lunebar's version, such as `'0.1.0'`. */
    version: Lunebar.VERSION,
    /** The machine's host name, for per-host files: `` bar.try_import(`hosts/${bar.hostname}.js`) ``. */
    hostname: GLib.get_host_name(),
    /** The config folder: `--config`, else `$XDG_CONFIG_HOME/lunebar`. */
    config_dir,
    try_import,
});

export default bar;
