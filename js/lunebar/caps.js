// `bar.caps` (capabilities.md): what the compositor backend can provide, fixed before the config
// runs. Frozen; reading a name that isn't a capability throws, with a suggestion.
import { closest } from './config.js';
import { host } from './host.js';

/**
 * @typedef {object} Caps
 * @property {boolean} workspaces `svc.compositor.workspaces`, `focus_workspace()`
 * @property {boolean} windows `windows`, `focused_window`, `window.focus()`, `window.close()`
 * @property {boolean} move_windows `window.move_to(workspace_id)`
 * @property {boolean} urgent windows and workspaces report `urgent`
 * @property {boolean} fullscreen windows report `fullscreen`, so `hide_on_fullscreen` works
 * @property {boolean} columns windows report `column` in a scrolling layout
 * @property {boolean} keyboard_layout `keyboard_layout`, `keyboard_layouts`, switching
 * @property {boolean} modes `mode`: Sway's binding mode, Hyprland's submap
 * @property {boolean} overview `overview`, `toggle_overview()`
 * @property {boolean} power_off_monitors `power_off_monitors()`
 * @property {boolean} quit `quit()`: ends the session
 * @property {boolean} blur the bar can ask for blur behind it
 * @property {boolean} popup_keys an open dropdown receives keys
 * @property {boolean} window_capture per-window capture is possible
 */

// Read by code that only passes the object along: awaiting it, JSON, the console.
const PASSED_THROUGH = new Set(['then', 'toJSON']);

/**
 * `caps`, frozen, throwing on unknown names.
 *
 * @param {Record<string, boolean>} caps
 * @returns {Readonly<Caps>}
 */
export function guard(caps) {
    const names = Object.keys(caps);
    const frozen = Object.freeze({ ...caps });
    const guarded = new Proxy(frozen, {
        get(target, name, receiver) {
            if (typeof name === 'symbol' || name in target || PASSED_THROUGH.has(name)) {
                return Reflect.get(target, name, receiver);
            }
            const near = closest(name, names);
            throw new Error(
                `bar.caps.${name}: unknown capability${near ? `; did you mean ${near}?` : ''}`,
            );
        },
    });
    // Every name the host sends is a capability `Caps` lists; tests/js/caps.js checks both ways.
    return /** @type {Readonly<Caps>} */ (/** @type {unknown} */ (guarded));
}

/** The running backend's capabilities. */
export const caps = guard(host.caps());
