// `svc` (services.md): the built-in services, each wrapped on first access and kept for the
// runtime. Reading a name that isn't a service throws, with a suggestion. Later issues add the
// rest (audio, network, ...).
import { closest } from './config.js';
import { wrap } from './service.js';

/**
 * @typedef {import('./signal.js').Signal} Signal
 *
 * @typedef {object} Workspace a live item of `svc.compositor.workspaces`
 * @property {string} id the compositor's id
 * @property {Signal} index 1-based position on its output
 * @property {Signal} name `null` when unnamed
 * @property {Signal} output the output's connector name, or `null`
 * @property {Signal} active shown on its output
 * @property {Signal} focused
 * @property {Signal} urgent
 * @property {() => void} focus
 *
 * @typedef {object} CompositorService
 * @property {true} available
 * @property {string} name `'niri'`, `'generic'`, ...: for compositor-specific commands only
 * @property {Signal} workspaces of `Workspace[]`, by output, then index
 * @property {Signal} windows of live windows
 * @property {Signal} focused_workspace a `Workspace` or `null`
 * @property {Signal} focused_window a window or `null`
 * @property {Signal} keyboard_layout
 * @property {Signal} keyboard_layouts
 * @property {Signal} overview
 * @property {(id: string) => void} focus_workspace
 * @property {(index: number) => void} set_keyboard_layout_index
 * @property {() => void} next_keyboard_layout
 * @property {() => void} toggle_overview
 * @property {() => void} power_off_monitors
 * @property {() => void} quit
 *
 * @typedef {{ compositor: CompositorService }} Services
 */

const NAMES = ['compositor'];

/** @type {Map<string, Record<string, any>>} */
const wrapped = new Map();

/** The built-in services: `svc.compositor`. */
export const svc = /** @type {Readonly<Services>} */ (
    /** @type {unknown} */ (
        new Proxy(
            {},
            {
                get(_, name) {
                    if (typeof name === 'symbol' || name === 'then' || name === 'toJSON') {
                        return undefined;
                    }
                    if (!NAMES.includes(name)) {
                        const near = closest(name, NAMES);
                        throw new Error(
                            `svc.${name}: no such service${near ? `; did you mean ${near}?` : ''}`,
                        );
                    }
                    let service = wrapped.get(name);
                    if (!service) {
                        service = wrap(name);
                        wrapped.set(name, service);
                    }
                    return service;
                },
                set: () => false,
                defineProperty: () => false,
            },
        )
    )
);
