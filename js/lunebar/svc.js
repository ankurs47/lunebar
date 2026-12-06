// `svc` (services.md): the built-in services, each wrapped on first access and kept for the
// runtime. Reading a name that isn't a service throws, with a suggestion. Later issues add the
// rest (network, Bluetooth, ...).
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
 * @typedef {object} Window a live item of `svc.compositor.windows`
 * @property {string} id
 * @property {Signal} title
 * @property {Signal} app_id
 * @property {Signal} workspace the workspace's id, or `null` where the backend can't tell
 * @property {Signal} output the output's connector name, or `null`
 * @property {Signal} focused
 * @property {Signal} urgent
 * @property {Signal} floating
 * @property {Signal} fullscreen
 * @property {Signal} column
 * @property {() => void} focus
 * @property {() => void} close
 * @property {(workspace_id: string) => void} move_to
 *
 * @typedef {object} CompositorService
 * @property {true} available
 * @property {string} name `'niri'`, `'generic'`, ...: for compositor-specific commands only
 * @property {Signal} workspaces of `Workspace[]`, by output, then index
 * @property {Signal} windows of `Window[]`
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
 * @typedef {import('./signal.js').State} Writable a writable signal: `set(v)` asks the service,
 *   and the value moves when the daemon confirms
 *
 * @typedef {object} AudioDevice a live item of `svc.audio.sinks` or `.sources`
 * @property {string} id the Pulse name
 * @property {Signal} name its description
 * @property {Signal} [short_name] the server's nickname for it, else `name`; a custom `source`
 *   may leave it out
 * @property {Signal} icon an icon name, or `null`
 * @property {Writable} volume percent; `NaN` when unknown
 * @property {Writable} muted
 * @property {Signal} default
 * @property {Signal} ports `{ id, name, available }[]`
 * @property {Writable} port the active port's id, or `null`
 * @property {() => void} make_default
 *
 * @typedef {object} AudioStream a live item of `svc.audio.streams` or `.recordings`
 * @property {number} id
 * @property {Signal} app the application's name, or `null`
 * @property {Signal} app_id for `bar.icon.app`, or `null`
 * @property {Signal} title the media's name, or `null`
 * @property {Writable} volume
 * @property {Writable} muted
 * @property {Signal} device the sink's or source's id
 * @property {(device_id: string) => void} move_to
 *
 * @typedef {object} AudioService
 * @property {Signal} available the audio server answers
 * @property {Signal} sink the default output, an `AudioDevice` or `null`
 * @property {Signal} source the default input, an `AudioDevice` or `null`
 * @property {Writable} volume the default output's level
 * @property {Writable} muted
 * @property {Writable} mic_volume the default input's level
 * @property {Writable} mic_muted
 * @property {Signal} sinks of `AudioDevice[]`, by name
 * @property {Signal} sources of `AudioDevice[]`, monitors left out
 * @property {Signal} streams of `AudioStream[]`: apps playing
 * @property {Signal} recordings of `AudioStream[]`: apps recording
 * @property {Signal} max_volume the highest level a write sets: `services.audio.max_volume`
 *
 * @typedef {{ compositor: CompositorService, audio: AudioService }} Services
 */

const NAMES = ['compositor', 'audio'];

/** @type {Map<string, Record<string, any>>} */
const wrapped = new Map();

/** The built-in services: `svc.compositor`, `svc.audio`. */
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
