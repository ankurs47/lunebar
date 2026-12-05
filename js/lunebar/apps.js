// `bar.apps` (api.md, "Apps"): installed apps' desktop entries, found from an `app_id` the same way
// app icons are (icons.md, "Resolving").
import { abortable } from './abortable.js';
import { call, host } from './host.js';

/**
 * @typedef {object} App
 * @property {string} id the desktop id, without `.desktop`
 * @property {string} name
 * @property {string | null} icon a theme icon name or a path
 * @property {readonly Readonly<{ id: string, name: string }>[]} actions its desktop actions
 *   ("New Private Window")
 * @property {() => void} launch starts the app
 * @property {(id: string) => void} launch_action starts one of its `actions`
 */

/**
 * The app `app_id` belongs to, or null; ends with the calling owner.
 *
 * @param {string} app_id a window's `app_id`
 * @returns {Promise<App | null>}
 */
async function lookup(app_id) {
    if (typeof app_id !== 'string') throw new TypeError('bar.apps.lookup: expected an app id');
    /** @type {{ id: string, name: string, icon: string | null,
     *   actions: { id: string, name: string }[] } | null} */
    const entry = await abortable((token) => call('app_lookup', app_id, token));
    if (!entry) return null;
    return Object.freeze({
        ...entry,
        actions: Object.freeze(entry.actions.map((a) => Object.freeze(a))),
        launch: () => host.app_launch(entry.id, null),
        launch_action: (/** @type {string} */ id) => host.app_launch(entry.id, id),
    });
}

/** `bar.apps.lookup(app_id)`. */
export const apps = Object.freeze({ lookup });
