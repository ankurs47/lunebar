// `svc` (services.md): the built-in services, each wrapped on first access and kept for the
// runtime. Reading a name that isn't a service throws, with a suggestion. Later issues add the
// rest (network, Bluetooth, ...). Every field is pending until the service's first snapshot; a
// value that doesn't apply is `null`.
//
// The typedefs below are what configs see of each service. A Rust test holds their names to the
// services' field tables and published items (src/testing/typedefs.rs); their value types are
// kept by hand.
import { did_you_mean, read_only } from './config.js';
import { notifications } from './notifications.js';
import { wrap } from './service.js';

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
 * @typedef {object} Workspace a live item of `svc.compositor.workspaces`
 * @property {string} id the compositor's id
 * @property {Signal<number>} index 1-based position on its output
 * @property {Signal<string | null>} name `null` when unnamed
 * @property {Signal<string | null>} output the output's connector name, or `null`
 * @property {Signal<boolean>} active shown on its output
 * @property {Signal<boolean>} focused
 * @property {Signal<boolean>} urgent
 * @property {() => void} focus
 *
 * @typedef {object} Window a live item of `svc.compositor.windows`
 * @property {string} id
 * @property {Signal<string>} title
 * @property {Signal<string>} app_id
 * @property {Signal<string | null>} workspace the workspace's id, or `null` where the backend
 *   can't tell
 * @property {Signal<string | null>} output the output's connector name, or `null`
 * @property {Signal<boolean>} focused
 * @property {Signal<boolean>} urgent
 * @property {Signal<boolean>} floating
 * @property {Signal<boolean>} fullscreen
 * @property {Signal<number | null>} column in a scrolling layout, else `null`
 * @property {() => void} focus
 * @property {() => void} close
 * @property {(workspace_id: string) => void} move_to
 *
 * @typedef {object} CompositorService
 * @property {true} available
 * @property {string} name `'hyprland'`, `'niri'`, `'generic'`, ...: for compositor-specific
 *   commands only
 * @property {Signal<Workspace[]>} workspaces by output, then index
 * @property {Signal<Window[]>} windows
 * @property {Signal<Workspace | null>} focused_workspace
 * @property {Signal<Window | null>} focused_window
 * @property {Signal<string | null>} keyboard_layout
 * @property {Signal<string[]>} keyboard_layouts
 * @property {Signal<string | null>} mode the binding mode or submap's name, `null` in the
 *   default one
 * @property {Signal<boolean>} overview
 * @property {(id: string) => void} focus_workspace
 * @property {(index: number) => void} set_keyboard_layout_index
 * @property {() => void} next_keyboard_layout
 * @property {() => void} toggle_overview
 * @property {() => void} power_off_monitors
 * @property {() => void} quit
 *
 * @typedef {{ id: string, name: string, available: boolean, kind: string | null }} AudioPort
 *   `kind` is the port's type (`'headphones'`, `'speaker'`, `'hdmi'`, ...) or `null`
 *
 * @typedef {object} AudioDevice a live item of `svc.audio.sinks` or `.sources`
 * @property {string} id the Pulse name
 * @property {Signal<string>} name its description
 * @property {Signal<string>} [short_name] the server's nickname for it, else `name`; a custom
 *   `source` may leave it out
 * @property {Signal<string | null>} icon an icon name, or `null`
 * @property {Signal<string | null>} [form_factor] `'headphone'`, `'headset'`, `'speaker'`,
 *   `'tv'`, ..., or `null`; a custom `source` may leave it out
 * @property {Writable<number | null>} volume percent; `null` without channels
 * @property {Writable<boolean>} muted
 * @property {Signal<boolean>} default
 * @property {Signal<AudioPort[]>} ports
 * @property {Writable<string | null>} port the active port's id, or `null`
 * @property {() => void} make_default
 *
 * @typedef {object} AudioStream a live item of `svc.audio.streams` or `.recordings`
 * @property {number} id
 * @property {Signal<string | null>} app the application's name, or `null`
 * @property {Signal<string | null>} app_id for `bar.icon.app`, or `null`
 * @property {Signal<string | null>} title the media's name, or `null`
 * @property {Writable<number | null>} volume
 * @property {Writable<boolean>} muted
 * @property {Signal<string | null>} device the sink's or source's id
 * @property {(device_id: string) => void} move_to
 *
 * @typedef {object} AudioService
 * @property {Signal<boolean>} available the audio server answers
 * @property {Signal<AudioDevice | null>} sink the default output
 * @property {Signal<AudioDevice | null>} source the default input
 * @property {Writable<number | null>} volume the default output's level
 * @property {Writable<boolean>} muted
 * @property {Writable<number | null>} mic_volume the default input's level
 * @property {Writable<boolean>} mic_muted
 * @property {Signal<AudioDevice[]>} sinks by name
 * @property {Signal<AudioDevice[]>} sources monitors left out
 * @property {Signal<AudioStream[]>} streams apps playing
 * @property {Signal<AudioStream[]>} recordings apps recording
 * @property {Signal<number>} max_volume the highest level a write sets:
 *   `services.audio.max_volume`
 *
 * @typedef {'charging' | 'discharging' | 'full' | 'not_charging' | 'empty' | 'unknown'}
 *   BatteryState
 *
 * @typedef {object} Battery a live item of `svc.battery.devices`
 * @property {string} id UPower's D-Bus path
 * @property {Signal<string | null>} name its model, or `null`
 * @property {Signal<string>} kind `'battery'` (a laptop's), `'mouse'`, `'keyboard'`,
 *   `'headset'`, ...
 * @property {Signal<number | null>} percent
 * @property {Signal<BatteryState>} state
 * @property {Signal<string | null>} icon UPower's icon name, or `null`
 *
 * @typedef {object} BatteryService
 * @property {Signal<boolean>} available UPower's display device is a present laptop battery
 * @property {Signal<number | null>} percent `null` without one
 * @property {Signal<BatteryState | null>} state `null` without one
 * @property {Signal<boolean>} on_battery running on the battery, AC unplugged
 * @property {Signal<number | null>} time_to_empty seconds; `null` when UPower doesn't know
 * @property {Signal<number | null>} time_to_full seconds; `null` when UPower doesn't know
 * @property {Signal<number | null>} rate watts; `null` when UPower doesn't know
 * @property {Signal<Battery[]>} devices laptop batteries first, then by kind; listed while
 *   UPower runs, laptop battery or not
 *
 * @typedef {'temperature' | 'fan' | 'voltage' | 'current' | 'power'} SensorKind
 *
 * @typedef {object} SensorReading a live item of `svc.sensors.readings`
 * @property {string} id `<chip>/<input>`: `k10temp/temp1`; `nvme@nvme1/temp1` when two chips share
 *   a name
 * @property {Signal<string>} chip the driver's name: `k10temp`, `amdgpu`, `nvme`
 * @property {Signal<string>} label the driver's label (`Tctl`), else the input (`temp1`)
 * @property {Signal<SensorKind>} kind
 * @property {Signal<number>} value °C, rpm, V, A or W
 * @property {Signal<number | null>} high the driver's maximum (a power's cap); `null` when unset
 * @property {Signal<number | null>} critical where the hardware shuts down or throttles; `null`
 *   when unset
 *
 * @typedef {object} SensorsService the hardware's own sensors, from hwmon
 * @property {Signal<boolean>} available any reading at all
 * @property {Signal<SensorReading[]>} readings chips by name, each chip's by kind then number
 * @property {Signal<SensorReading | null>} cpu the CPU's temperature reading: `services.sensors
 *   .temperature`'s, else the first known CPU driver's
 * @property {Signal<number | null>} temperature `cpu`'s value, °C
 *
 * @typedef {object} SystemMemory a live record: each key a signal; bytes, `null` until read
 * @property {Signal<number | null>} total
 * @property {Signal<number | null>} used what isn't available
 * @property {Signal<number | null>} available what programs can still have, cache included
 * @property {Signal<number | null>} cached the page cache and buffers
 * @property {Signal<number | null>} percent `used` of `total`, 0–100
 *
 * @typedef {object} SystemSwap a live record: each key a signal; bytes, `null` until read
 * @property {Signal<number | null>} total 0 without swap
 * @property {Signal<number | null>} used
 * @property {Signal<number | null>} percent `null` without swap
 *
 * @typedef {object} SystemCore a live item of `svc.system.cores`
 * @property {string} id `cpu0`, `cpu1`, ...: the core's number, offline ones skipped
 * @property {Signal<number | null>} usage percent over the last reading
 * @property {Signal<number | null>} frequency Hz; `null` without cpufreq (most VMs)
 *
 * @typedef {object} SystemDisk a live item of `svc.system.disks`: a mounted block device
 * @property {string} id its mount path
 * @property {Signal<string>} mount
 * @property {Signal<string>} device `/dev/nvme0n1p3`
 * @property {Signal<string>} fs `ext4`, `btrfs`, ...
 * @property {Signal<number>} total bytes
 * @property {Signal<number>} used bytes
 * @property {Signal<number>} available bytes an unprivileged program can still write
 * @property {Signal<number | null>} percent `used` of what's usable (the root reserve left out)
 *
 * @typedef {object} SystemProcess a live item of `svc.system.processes`
 * @property {number} id its pid
 * @property {Signal<string>} name the kernel's name for it (15 characters at most)
 * @property {Signal<number>} cpu percent of one core over the last reading: 200 is two cores
 * @property {Signal<number>} memory resident bytes
 * @property {Signal<number | null>} memory_percent of the machine's memory
 *
 * @typedef {object} SystemService the machine's load, from /proc
 * @property {Signal<boolean>} available /proc/stat could be read
 * @property {Signal<number | null>} cpu percent of all cores; `null` until two readings
 * @property {Signal<number[]>} cpu_history the last 60 `cpu` readings, oldest first; cleared when
 *   reading starts after every feed stopped
 * @property {Signal<string | null>} cpu_model `AMD Ryzen 7 3700X 8-Core Processor`; `null` on ARM,
 *   whose kernels name no CPU
 * @property {Signal<number | null>} threads online cores
 * @property {SystemMemory} memory
 * @property {SystemSwap} swap
 * @property {Signal<number[] | null>} load the 1, 5 and 15 minute load averages
 * @property {Signal<number | null>} uptime seconds since boot
 * @property {Signal<number>} interval seconds between readings: `services.system.interval`, else 2
 * @property {Signal<SystemCore[]>} cores by number
 * @property {Signal<number | null>} cpu_frequency the cores' average clock, Hz
 * @property {Signal<SystemDisk[]>} disks by mount path; read every 30 s
 * @property {Signal<SystemProcess[]>} processes the five busiest on the CPU, most first; scanned
 *   only while read
 *
 * @typedef {object} LocationService pending until the first answer
 * @property {Signal<boolean>} available `false`: no source knows where the machine is
 * @property {Signal<number | null>} latitude degrees; `null` without a location
 * @property {Signal<number | null>} longitude degrees; `null` without a location
 * @property {Signal<number | null>} accuracy metres; `null` for the time zone's
 * @property {Signal<'geoclue' | 'time_zone' | null>} source `'time_zone'` is its principal
 *   city; `null` without one
 *
 * @typedef {object} BrightnessDisplay a live item of `svc.brightness.displays`
 * @property {string} id `'backlight:<name>'` or `'ddc:<bus>'`
 * @property {Signal<string>} name `'Built-in display'`, or the monitor's model
 * @property {Signal<'backlight' | 'ddc'>} kind
 * @property {Writable<number | null>} level 0–100; `null` until a monitor's first read
 * @property {Signal<string | null>} output the connector it shows on, or `null`
 *
 * @typedef {object} BrightnessService
 * @property {Signal<boolean>} available there is a display to set
 * @property {Writable<number | null>} level the first display's: the backlight, else the first
 *   monitor
 * @property {Signal<BrightnessDisplay[]>} displays backlights first, then monitors by bus
 * @property {(intent: 'live') => void} hold reads DDC/CI monitors every 2 s rather than 30 s
 *   until the current owner goes
 *
 * @typedef {object} BluetoothDevice a live item of `svc.bluetooth.devices`
 * @property {string} id its address, `'AA:BB:CC:DD:EE:FF'`
 * @property {Signal<string>} name its alias: the name given it, else its own
 * @property {Signal<string | null>} icon BlueZ's icon name, such as `'audio-headset'`
 * @property {Signal<boolean>} paired
 * @property {Writable<boolean>} trusted may connect on its own
 * @property {Signal<boolean>} connected
 * @property {Signal<boolean>} busy a connect, disconnect or pair from the bar is under way
 * @property {Signal<number | null>} battery percent, where the device reports it
 * @property {() => Promise<void>} connect_device resolves once connected
 * @property {() => Promise<void>} disconnect_device
 * @property {() => Promise<void>} pair pairs and trusts it; a code to confirm needs an agent
 *   (such as blueman's) running
 * @property {() => Promise<void>} forget removes it and its pairing
 *
 * @typedef {object} BluetoothService
 * @property {Signal<boolean>} available there is an adapter
 * @property {Writable<boolean>} powered the adapter is on
 * @property {Signal<boolean>} discovering the adapter is scanning, for whoever asked
 * @property {Signal<BluetoothDevice[]>} devices paired, connected, and named ones a scan found:
 *   connected first, then paired, then by name
 * @property {(intent: 'discovery') => void} hold scans while the adapter is on, until the
 *   current owner goes
 *
 * @typedef {object} PowerService
 * @property {Signal<boolean>} available logind runs
 * @property {Writable<string | null>} profile `'power-saver'`, `'balanced'`, `'performance'`;
 *   `null` without power-profiles-daemon
 * @property {Signal<string[]>} profiles the profiles offered, saver to performance
 * @property {Signal<string | null>} degraded why performance is held back, or `null`
 * @property {Signal<{ suspend: boolean, hibernate: boolean, reboot: boolean,
 *   power_off: boolean }>} can what logind allows
 * @property {Writable<boolean>} stay_awake the session is kept from idling (needs
 *   `bar.caps.stay_awake`)
 * @property {() => Promise<void>} lock locks the session (its locker answers logind)
 * @property {() => Promise<void>} suspend
 * @property {() => Promise<void>} hibernate
 * @property {() => Promise<void>} reboot
 * @property {() => Promise<void>} power_off
 *
 * @typedef {'wifi' | 'ethernet' | 'vpn' | 'other'} LinkKind
 *
 * @typedef {object} NetworkLink a live item of `svc.network.links`: an active connection
 * @property {string} id its D-Bus path
 * @property {Signal<LinkKind>} kind
 * @property {Signal<string>} name the profile's name (for Wi-Fi, usually the SSID)
 * @property {Signal<string | null>} device its interface, or `null`
 * @property {Signal<number | null>} strength Wi-Fi signal percent; `null` otherwise
 * @property {Signal<string[]>} addresses CIDRs
 * @property {Signal<string | null>} gateway
 * @property {Signal<string[]>} dns
 * @property {Signal<string | null>} hw_address the device's MAC, or `null`
 * @property {() => Promise<void>} deactivate
 *
 * @typedef {object} WifiNetwork a live item of `svc.network.networks`
 * @property {string} id the SSID
 * @property {Signal<string>} ssid
 * @property {Signal<number | null>} strength percent
 * @property {Signal<'open' | 'wep' | 'wpa2' | 'wpa3' | 'enterprise'>} security
 * @property {Signal<'2.4' | '5' | '6' | null>} band GHz
 * @property {Signal<boolean>} active
 * @property {Signal<boolean>} known a saved profile exists
 * @property {(opts?: { password?: string }) => Promise<void>} join resolves once connected;
 *   rejects with the reason ("needs a password", "couldn't connect")
 * @property {() => Promise<void>} forget deletes its saved profiles, disconnecting it if
 *   connected; rejects "not saved"
 *
 * @typedef {object} NetworkProfile a live item of `svc.network.connections`
 * @property {string} id its UUID
 * @property {Signal<string>} name
 * @property {Signal<LinkKind>} kind
 * @property {Signal<boolean>} active
 * @property {() => Promise<void>} activate resolves once up
 * @property {() => Promise<void>} deactivate
 *
 * @typedef {object} NetworkService
 * @property {Signal<boolean>} available NetworkManager runs
 * @property {Signal<'connected' | 'connecting' | 'disconnected' | 'asleep'>} state
 * @property {Signal<'full' | 'limited' | 'portal' | 'none' | 'unknown'>} connectivity
 * @property {Signal<NetworkLink | null>} primary the link carrying the default route
 * @property {Signal<NetworkLink[]>} links the primary first
 * @property {Signal<boolean>} has_wifi
 * @property {Writable<boolean>} wifi_enabled the Wi-Fi radio
 * @property {Signal<WifiNetwork[]>} networks scanned while read: active first, then by
 *   strength
 * @property {Signal<NetworkProfile[]>} connections the saved profiles, by name
 * @property {Signal<number | null>} rx_rate the primary link's bytes per second, counted while
 *   read; `null` until counted
 * @property {Signal<number | null>} tx_rate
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
 * @property {Signal<string | null>} sni_id the app's own name for it (SNI's `Id`: `'steam'`)
 * @property {Signal<string | null>} title its title, else its `sni_id`
 * @property {Signal<string | null>} icon a theme icon name or a file (pixels are written out as
 *   PNG files)
 * @property {Signal<'active' | 'passive' | 'attention'>} status
 * @property {Signal<string | null>} tooltip plain text
 * @property {Signal<boolean>} has_menu
 * @property {Signal<boolean>} menu_only a click should open the menu rather than activate it
 * @property {() => Promise<boolean>} activate its primary action; `false` when it has none
 *   (libappindicator's apps), whose click means the menu
 * @property {() => void} secondary_activate
 * @property {(dir: 'up' | 'down' | 'left' | 'right') => void} scroll
 * @property {(parent?: number) => Promise<TrayMenuEntry[]>} menu the entries of its menu, or
 *   under the entry `parent`, after letting the app fill them
 * @property {(entry_id: number) => void} click_menu
 *
 * @typedef {object} TrayService
 * @property {Signal<boolean>} available the bar is registered as a StatusNotifierHost
 * @property {Signal<TrayItem[]>} items in order of registration
 *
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
 * @typedef {object} MediaCan what a player lets a client do
 * @property {boolean} play
 * @property {boolean} pause
 * @property {boolean} next
 * @property {boolean} previous
 * @property {boolean} seek
 * @property {boolean} raise brings its window forward
 *
 * @typedef {object} MediaPlayer a live item of `svc.media.players`: an MPRIS player
 * @property {string} id its bus name
 * @property {Signal<string>} name its own name for itself (`'Spotify'`)
 * @property {Signal<string | null>} app_id its desktop entry, for `bar.icon.app`
 * @property {Signal<'playing' | 'paused' | 'stopped'>} status
 * @property {Signal<string | null>} title
 * @property {Signal<string | null>} artist the artists, joined
 * @property {Signal<string | null>} album
 * @property {Signal<string | null>} art_url a `file://` or `https://` URL, for `w.image`
 * @property {Signal<number | null>} length seconds; `null` for a stream with no end
 * @property {Writable<number | null>} volume percent; `null` when the player has none
 * @property {Writable<boolean | null>} shuffle `null` when the player can't
 * @property {Writable<'none' | 'track' | 'playlist' | null>} repeat `null` when the player
 *   can't
 * @property {Signal<number>} rate the playback speed, 1 for normal
 * @property {Signal<MediaCan>} can
 * @property {() => void} play
 * @property {() => void} pause
 * @property {() => void} play_pause
 * @property {() => void} stop
 * @property {() => void} next
 * @property {() => void} previous
 * @property {() => void} raise
 *
 * @typedef {object} MediaService
 * @property {Signal<boolean>} available the session bus answers
 * @property {Signal<MediaPlayer[]>} players by name
 * @property {Signal<MediaPlayer | null>} player the one that started playing last, kept
 *   while it plays or nothing else does
 * @property {Writable<number | null>} position seconds into the current player's track,
 *   counted on while it plays; `null` until read. Setting it seeks
 * @property {() => void} play controls act on the current player
 * @property {() => void} pause
 * @property {() => void} play_pause
 * @property {() => void} stop
 * @property {() => void} next
 * @property {() => void} previous
 * @property {() => void} raise
 *
 * @typedef {{ compositor: CompositorService, audio: AudioService, battery: BatteryService,
 *   bluetooth: BluetoothService,
 *   brightness: BrightnessService, location: LocationService, media: MediaService,
 *   power: PowerService, network: NetworkService, sensors: SensorsService,
 *   system: SystemService, tray: TrayService,
 *   notifications: NotificationsService }} Services
 */

/** The services written in JS, by name; the rest are Rust's, wrapped. */
const IN_JS = /** @type {Record<string, () => Record<string, any>>} */ ({ notifications });

const NAMES = [
    'compositor',
    'audio',
    'battery',
    'bluetooth',
    'brightness',
    'location',
    'media',
    'power',
    'network',
    'sensors',
    'system',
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
