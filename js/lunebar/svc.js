// `svc` (services.md): the built-in services, each wrapped on first access and kept for the
// runtime. Reading a name that isn't a service throws, with a suggestion. Every field is pending
// until the service's first snapshot; a value that doesn't apply is `null`.
//
// The built-in Rust services' types are generated from `schema/services.json` into
// `service_types.d.ts` and re-exported here so configs and built-ins import them from `svc.js`.
import { did_you_mean, read_only } from './config.js';
import { notifications } from './notifications.js';
import { wrap } from './service.js';
import { TABLES } from './service_tables.js';

/**
 * @template [T=any]
 * @typedef {import('./signal.js').Signal<T>} Signal
 */

/**
 * A writable signal: `set(v)` asks the service, and the value moves when the daemon confirms.
 *
 * @template [T=any]
 * @typedef {import('./signal.js').Writable<T>} Writable
 */

/**
 * @typedef {import('./service_types.js').AudioPort} AudioPort
 * @typedef {import('./service_types.js').BatteryState} BatteryState
 * @typedef {import('./service_types.js').SensorKind} SensorKind
 * @typedef {import('./service_types.js').LinkKind} LinkKind
 * @typedef {import('./service_types.js').TrayMenuEntry} TrayMenuEntry
 * @typedef {import('./service_types.js').MediaCan} MediaCan
 * @typedef {import('./service_types.js').Workspace} Workspace
 * @typedef {import('./service_types.js').Window} Window
 * @typedef {import('./service_types.js').CompositorService} CompositorService
 * @typedef {import('./service_types.js').AudioDevice} AudioDevice
 * @typedef {import('./service_types.js').AudioStream} AudioStream
 * @typedef {import('./service_types.js').AudioService} AudioService
 * @typedef {import('./service_types.js').Battery} Battery
 * @typedef {import('./service_types.js').BatteryService} BatteryService
 * @typedef {import('./service_types.js').BluetoothDevice} BluetoothDevice
 * @typedef {import('./service_types.js').BluetoothService} BluetoothService
 * @typedef {import('./service_types.js').BrightnessDisplay} BrightnessDisplay
 * @typedef {import('./service_types.js').BrightnessService} BrightnessService
 * @typedef {import('./service_types.js').LocationService} LocationService
 * @typedef {import('./service_types.js').MediaPlayer} MediaPlayer
 * @typedef {import('./service_types.js').MediaService} MediaService
 * @typedef {import('./service_types.js').PowerService} PowerService
 * @typedef {import('./service_types.js').NetworkLink} NetworkLink
 * @typedef {import('./service_types.js').WifiNetwork} WifiNetwork
 * @typedef {import('./service_types.js').NetworkProfile} NetworkProfile
 * @typedef {import('./service_types.js').NetworkService} NetworkService
 * @typedef {import('./service_types.js').SensorReading} SensorReading
 * @typedef {import('./service_types.js').SensorsService} SensorsService
 * @typedef {import('./service_types.js').SystemMemory} SystemMemory
 * @typedef {import('./service_types.js').SystemSwap} SystemSwap
 * @typedef {import('./service_types.js').SystemCore} SystemCore
 * @typedef {import('./service_types.js').SystemDisk} SystemDisk
 * @typedef {import('./service_types.js').SystemProcess} SystemProcess
 * @typedef {import('./service_types.js').SystemService} SystemService
 * @typedef {import('./service_types.js').TrayItem} TrayItem
 * @typedef {import('./service_types.js').TrayService} TrayService
 */

/**
 * @typedef {object} NotificationsService the notification daemon's state (a JS service)
 * @property {Signal<boolean>} available a daemon Lunebar supports runs
 * @property {Signal<'swaync' | 'mako' | 'dunst' | null>} daemon
 * @property {Signal<number>} count the notifications the daemon shows or holds back
 * @property {Writable<boolean>} dnd do not disturb
 * @property {Signal<import('./notifications.js').Can>} can what the daemon lets Lunebar do
 * @property {Signal<import('./notifications.js').Entry[]>} history newest first; empty without
 *   `can.history`
 * @property {() => void} toggle_panel opens or closes the daemon's panel, or Lunebar's centre
 * @property {(id: number) => void} dismiss removes one from the daemon (or hides it)
 * @property {() => void} clear dismisses all
 * @property {(id: number, key: string) => void} invoke runs a shown notification's action
 *
 * @typedef {import('./service_types.js').BuiltinServices & { notifications: NotificationsService }}
 *   Services
 */

/** The services written in JS, by name; the rest are Rust's, wrapped. */
const IN_JS = /** @type {Record<string, () => Record<string, any>>} */ ({ notifications });

const NAMES = [...Object.keys(TABLES), ...Object.keys(IN_JS)];

/** @type {Map<string, Record<string, any>>} */
const wrapped = new Map();

/** The built-in services: `svc.compositor`, `svc.audio`, `svc.network`, `svc.battery`, ... */
export const svc = /** @type {Readonly<Services>} */ (
    /** @type {unknown} */ (
        read_only(Object.create(null), (name) => {
            if (!NAMES.includes(name)) {
                throw new Error(`svc.${name}: no such service${did_you_mean(name, NAMES)}`);
            }
            let service = wrapped.get(name);
            if (!service) {
                service = IN_JS[name]?.() ?? wrap(name);
                wrapped.set(name, service);
            }
            return service;
        })
    )
);
