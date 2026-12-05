// What the compositor built-ins share (builtins.md, "Compositor"): the `source` check, which
// output an item is on, app icons and window titles in markup.
import { icon } from '../icons/icon.js';
import { Signal } from '../signal.js';
import { icon as icon_widget } from '../widgets/icon.js';

/** @typedef {import('../svc.js').Window} Window */

/**
 * A `source` check: an object with a signal named `field`.
 *
 * @param {string} field
 * @returns {import('../widgets/props.js').Check}
 */
export const service_with = (field) => (v) =>
    /** @type {any} */ (v)?.[field] instanceof Signal ? null : `a service with ${field}`;

/**
 * Whether an item on `on` belongs on the bar on `connector`: one whose output is unknown, or a bar
 * whose output is, belongs on every bar.
 *
 * @param {string | null} on the item's output
 * @param {string | null} connector the bar's
 */
export const on_output = (on, connector) => on === null || connector === null || on === connector;

/**
 * An app's icon, `app_id` read when it changes; none while it's null.
 *
 * @param {() => string | null} app_id
 */
export const app_icon = (app_id) =>
    icon_widget(
        () => {
            const id = app_id();
            return id === null ? null : icon.app(id);
        },
        { class: 'app_icon' },
    );

/**
 * A window's title, or its app id when it has none.
 *
 * @param {Window} win
 * @returns {string}
 */
export const title_of = (win) => win.title.get() || win.app_id.get();

/**
 * `s` with Pango markup's special characters escaped, for a tooltip that shows a window title.
 *
 * @param {string} s
 */
export const escape_markup = (s) => s.replace(/[&<>"']/g, (c) => `&#${c.charCodeAt(0)};`);
