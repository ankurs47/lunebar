// `svc` (services.md): the built-in services, each wrapped on first access and kept for the
// runtime. Reading a name that isn't a service throws, with a suggestion. Later issues add the
// rest (network, Bluetooth, ...). Every field is pending until the service's first snapshot; a
// value that doesn't apply is `null`.
import { did_you_mean, read_only } from './config.js';
import { notifications } from './notifications.js';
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
 * @property {Signal} column in a scrolling layout, else `null`
 * @property {() => void} focus
 * @property {() => void} close
 * @property {(workspace_id: string) => void} move_to
 *
 * @typedef {object} CompositorService
 * @property {true} available
 * @property {string} name `'hyprland'`, `'niri'`, `'generic'`, ...: for compositor-specific
 *   commands only
 * @property {Signal} workspaces of `Workspace[]`, by output, then index
 * @property {Signal} windows of `Window[]`
 * @property {Signal} focused_workspace a `Workspace` or `null`
 * @property {Signal} focused_window a window or `null`
 * @property {Signal} keyboard_layout
 * @property {Signal} keyboard_layouts
 * @property {Signal} mode the binding mode or submap's name, `null` in the default one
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
 * @property {Signal} [form_factor] `'headphone'`, `'headset'`, `'speaker'`, `'tv'`, ..., or
 *   `null`; a custom `source` may leave it out
 * @property {Writable} volume percent; `null` without channels
 * @property {Writable} muted
 * @property {Signal} default
 * @property {Signal} ports `{ id, name, available, kind }[]`; `kind` is the port's type
 *   (`'headphones'`, `'speaker'`, `'hdmi'`, ...) or `null`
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
 * @typedef {object} Battery a live item of `svc.battery.devices`
 * @property {string} id UPower's D-Bus path
 * @property {Signal} name its model, or `null`
 * @property {Signal} kind `'battery'` (a laptop's), `'mouse'`, `'keyboard'`, `'headset'`, ...
 * @property {Signal} percent
 * @property {Signal} state `'charging'`, `'discharging'`, `'full'`, `'not_charging'`,
 *   `'empty'` or `'unknown'`
 * @property {Signal} icon UPower's icon name, or `null`
 *
 * @typedef {object} BatteryService
 * @property {Signal} available UPower's display device is a present laptop battery
 * @property {Signal} percent `null` without one
 * @property {Signal} state as a `Battery`'s; `null` without one
 * @property {Signal} on_battery running on the battery, AC unplugged
 * @property {Signal} time_to_empty seconds; `null` when UPower doesn't know
 * @property {Signal} time_to_full seconds; `null` when UPower doesn't know
 * @property {Signal} rate watts; `null` when UPower doesn't know
 * @property {Signal} devices of `Battery[]`: laptop batteries first, then by kind; listed while
 *   UPower runs, laptop battery or not
 *
 * @typedef {object} LocationService pending until the first answer
 * @property {Signal} available `false`: no source knows where the machine is
 * @property {Signal} latitude degrees; `null` without a location
 * @property {Signal} longitude degrees; `null` without a location
 * @property {Signal} accuracy metres; `null` for the time zone's
 * @property {Signal} source `'geoclue'` or `'time_zone'` (its principal city); `null` without one
 *
 * @typedef {object} BrightnessDisplay a live item of `svc.brightness.displays`
 * @property {string} id `'backlight:<name>'` or `'ddc:<bus>'`
 * @property {Signal} name `'Built-in display'`, or the monitor's model
 * @property {Signal} kind `'backlight'` or `'ddc'`
 * @property {Writable} level 0–100; `null` until a monitor's first read
 * @property {Signal} output the connector it shows on, or `null`
 *
 * @typedef {object} BrightnessService
 * @property {Signal} available there is a display to set
 * @property {Writable} level the first display's: the backlight, else the first monitor
 * @property {Signal} displays of `BrightnessDisplay[]`: backlights first, then monitors by bus
 * @property {(intent: 'live') => void} hold reads DDC/CI monitors every 2 s rather than 30 s
 *   until the current owner goes
 *
 * @typedef {object} PowerService
 * @property {Signal} available logind runs
 * @property {Writable} profile `'power-saver'`, `'balanced'`, `'performance'`; `null` without
 *   power-profiles-daemon
 * @property {Signal} profiles the profiles offered, saver to performance
 * @property {Signal} degraded why performance is held back, or `null`
 * @property {Signal} can what logind allows, `{ suspend, hibernate, reboot, power_off }`
 * @property {() => Promise<void>} lock locks the session (its locker answers logind)
 * @property {() => Promise<void>} suspend
 * @property {() => Promise<void>} hibernate
 * @property {() => Promise<void>} reboot
 * @property {() => Promise<void>} power_off
 *
 * @typedef {object} NetworkLink a live item of `svc.network.links`: an active connection
 * @property {string} id its D-Bus path
 * @property {Signal} kind `'wifi'`, `'ethernet'`, `'vpn'` or `'other'`
 * @property {Signal} name the profile's name (for Wi-Fi, usually the SSID)
 * @property {Signal} device its interface, or `null`
 * @property {Signal} strength Wi-Fi signal percent; `null` otherwise
 * @property {Signal} addresses CIDRs, `string[]`
 * @property {Signal} gateway or `null`
 * @property {Signal} dns `string[]`
 * @property {Signal} hw_address the device's MAC, or `null`
 * @property {() => Promise<void>} deactivate
 *
 * @typedef {object} WifiNetwork a live item of `svc.network.networks`
 * @property {string} id the SSID
 * @property {Signal} ssid
 * @property {Signal} strength percent
 * @property {Signal} security `'open'`, `'wep'`, `'wpa2'`, `'wpa3'` or `'enterprise'`
 * @property {Signal} band `'2.4'`, `'5'`, `'6'` or `null`
 * @property {Signal} active
 * @property {Signal} known a saved profile exists
 * @property {(opts?: { password?: string }) => Promise<void>} join resolves once connected;
 *   rejects with the reason ("needs a password", "couldn't connect")
 *
 * @typedef {object} NetworkProfile a live item of `svc.network.connections`
 * @property {string} id its UUID
 * @property {Signal} name
 * @property {Signal} kind as a link's
 * @property {Signal} active
 * @property {() => Promise<void>} activate resolves once up
 * @property {() => Promise<void>} deactivate
 *
 * @typedef {object} NetworkService
 * @property {Signal} available NetworkManager runs
 * @property {Signal} state `'connected'`, `'connecting'`, `'disconnected'` or `'asleep'`
 * @property {Signal} connectivity `'full'`, `'limited'`, `'portal'`, `'none'` or `'unknown'`
 * @property {Signal} primary the link carrying the default route, a `NetworkLink` or `null`
 * @property {Signal} links of `NetworkLink[]`, the primary first
 * @property {Signal} has_wifi
 * @property {Writable} wifi_enabled the Wi-Fi radio
 * @property {Signal} networks of `WifiNetwork[]`, scanned while read: active first, then by
 *   strength
 * @property {Signal} connections of `NetworkProfile[]`, the saved profiles, by name
 * @property {Signal} rx_rate the primary link's bytes per second, counted while read; `null`
 *   until counted
 * @property {Signal} tx_rate
 * @property {() => Promise<void>} scan resolves when the results are in
 *
 * @typedef {object} TrayMenuEntry one entry of a tray item's menu, a plain object
 * @property {number} id
 * @property {string} label mnemonic underscores taken out
 * @property {string | null} icon a theme icon name or a file
 * @property {boolean} enabled
 * @property {boolean} separator
 * @property {'check' | 'radio' | null} toggle
 * @property {boolean} checked
 * @property {boolean} submenu it opens a submenu; its `children` may come only from
 *   `item.menu(entry.id)`
 * @property {TrayMenuEntry[]} children
 *
 * @typedef {object} TrayItem a live item of `svc.tray.items`: an app's StatusNotifierItem
 * @property {string} id its bus name and object path
 * @property {Signal} sni_id the app's own name for it (SNI's `Id`: `'steam'`), or `null`
 * @property {Signal} title its title, else its `sni_id`; or `null`
 * @property {Signal} icon a theme icon name or a file (pixels are written out as PNG files), or `null`
 * @property {Signal} status `'active'`, `'passive'` or `'attention'`
 * @property {Signal} tooltip plain text, or `null`
 * @property {Signal} has_menu
 * @property {Signal} menu_only a click should open the menu rather than activate it
 * @property {() => Promise<boolean>} activate its primary action; `false` when it has none
 *   (libappindicator's apps), whose click means the menu
 * @property {() => void} secondary_activate
 * @property {(dir: 'up' | 'down' | 'left' | 'right') => void} scroll
 * @property {(parent?: number) => Promise<TrayMenuEntry[]>} menu the entries of its menu, or
 *   under the entry `parent`, after letting the app fill them
 * @property {(entry_id: number) => void} click_menu
 *
 * @typedef {object} TrayService
 * @property {Signal} available the bar is registered as a StatusNotifierHost
 * @property {Signal} items of `TrayItem[]`, in order of registration
 *
 * @typedef {object} NotificationsService the notification daemon's state (a JS service)
 * @property {Signal} available a daemon Lunebar supports runs
 * @property {Signal} daemon `'swaync'`, `'mako'`, `'dunst'`, or `null`
 * @property {Signal} count the notifications the daemon shows or holds back
 * @property {Writable} dnd do not disturb
 * @property {Signal} can `{ panel, dnd, history, dismiss, actions }`: what the daemon lets
 *   Lunebar do
 * @property {Signal} history of `Entry[]`, newest first; empty without `can.history`
 * @property {() => void} toggle_panel opens or closes the daemon's panel, or Lunebar's centre
 * @property {(id: number) => void} dismiss removes one from the daemon (or hides it)
 * @property {() => void} clear dismisses all
 * @property {(id: number, key: string) => void} invoke runs a shown notification's action
 *
 * @typedef {{ compositor: CompositorService, audio: AudioService, battery: BatteryService,
 *   brightness: BrightnessService, location: LocationService, power: PowerService,
 *   network: NetworkService, tray: TrayService, notifications: NotificationsService }} Services
 */

/** The services written in JS, by name; the rest are Rust's, wrapped. */
const IN_JS = /** @type {Record<string, () => Record<string, any>>} */ ({ notifications });

const NAMES = [
    'compositor',
    'audio',
    'battery',
    'brightness',
    'location',
    'power',
    'network',
    'tray',
    ...Object.keys(IN_JS),
];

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
