// Generated from contract/services.json by tools/schema/services.py. Do not edit by hand.

import type { Signal, Writable } from '../reactive/signal.js';

/** `kind` is the port's type (`'headphones'`, `'speaker'`, `'hdmi'`, ...) or `null` */
export interface AudioPort {
    id: string;
    name: string;
    available: boolean;
    kind: string | null;
}

export type BatteryState =
    | 'charging'
    | 'discharging'
    | 'full'
    | 'not_charging'
    | 'empty'
    | 'unknown';

export type SensorKind = 'temperature' | 'fan' | 'voltage' | 'current' | 'power';

export type LinkKind = 'wifi' | 'ethernet' | 'vpn' | 'other';

/** one entry of a tray item's menu, a plain object */
export interface TrayMenuEntry {
    id: number;
    /** mnemonic underscores taken out */
    label: string;
    /** a theme icon name or a file */
    icon: string | null;
    enabled: boolean;
    separator: boolean;
    toggle: 'check' | 'radio' | null;
    checked: boolean;
    /** it opens a submenu; its `children` may come only from `item.menu(entry.id)` */
    submenu: boolean;
    children: TrayMenuEntry[];
}

/** what a player lets a client do */
export interface MediaCan {
    play: boolean;
    pause: boolean;
    next: boolean;
    previous: boolean;
    seek: boolean;
    /** brings its window forward */
    raise: boolean;
}

/** a live item of `svc.compositor.workspaces` */
export interface Workspace {
    /** the compositor's id */
    id: string;
    /** 1-based position on its output */
    index: Signal<number>;
    /** `null` when unnamed */
    name: Signal<string | null>;
    /** the output's connector name, or `null` */
    output: Signal<string | null>;
    /** shown on its output */
    active: Signal<boolean>;
    focused: Signal<boolean>;
    urgent: Signal<boolean>;
    focus: () => void;
}

/** a live item of `svc.compositor.windows` */
export interface Window {
    id: string;
    title: Signal<string>;
    app_id: Signal<string>;
    /** the workspace's id, or `null` where the backend can't tell */
    workspace: Signal<string | null>;
    /** the output's connector name, or `null` */
    output: Signal<string | null>;
    focused: Signal<boolean>;
    urgent: Signal<boolean>;
    floating: Signal<boolean>;
    fullscreen: Signal<boolean>;
    /** in a scrolling layout, else `null` */
    column: Signal<number | null>;
    focus: () => void;
    close: () => void;
    move_to: (workspace_id: string) => void;
}

export interface CompositorService {
    available: true;
    /** 'hyprland', 'niri', 'generic', ...: for compositor-specific commands only */
    name: string;
    /** by output, then index */
    workspaces: Signal<Workspace[]>;
    windows: Signal<Window[]>;
    focused_workspace: Signal<Workspace | null>;
    focused_window: Signal<Window | null>;
    keyboard_layout: Signal<string | null>;
    keyboard_layouts: Signal<string[]>;
    /** the binding mode or submap's name, `null` in the default one */
    mode: Signal<string | null>;
    overview: Signal<boolean>;
    focus_workspace: (id: string) => void;
    set_keyboard_layout_index: (index: number) => void;
    next_keyboard_layout: () => void;
    toggle_overview: () => void;
    power_off_monitors: () => void;
    quit: () => void;
}

/** a live item of `svc.audio.sinks` or `.sources` */
export interface AudioDevice {
    /** the Pulse name */
    id: string;
    /** its description */
    name: Signal<string>;
    /** the server's nickname for it, else `name`; a custom `source` may leave it out */
    short_name?: Signal<string>;
    /** an icon name, or `null` */
    icon: Signal<string | null>;
    /**
     * 'headphone', 'headset', 'speaker', 'tv', ..., or `null`; a custom `source` may leave it out
     */
    form_factor?: Signal<string | null>;
    /** percent; `null` without channels */
    volume: Writable<number | null>;
    muted: Writable<boolean>;
    default: Signal<boolean>;
    ports: Signal<AudioPort[]>;
    /** the active port's id, or `null` */
    port: Writable<string | null>;
    make_default: () => void;
}

/** a live item of `svc.audio.streams` or `.recordings` */
export interface AudioStream {
    id: number;
    /** the application's name, or `null` */
    app: Signal<string | null>;
    /** for `bar.icon.app`, or `null` */
    app_id: Signal<string | null>;
    /** the media's name, or `null` */
    title: Signal<string | null>;
    volume: Writable<number | null>;
    muted: Writable<boolean>;
    /** the sink's or source's id */
    device: Signal<string | null>;
    move_to: (device_id: string) => void;
}

export interface AudioService {
    /** the audio server answers */
    available: Signal<boolean>;
    /** by name */
    sinks: Signal<AudioDevice[]>;
    /** monitors left out */
    sources: Signal<AudioDevice[]>;
    /** the default output */
    sink: Signal<AudioDevice | null>;
    /** the default input */
    source: Signal<AudioDevice | null>;
    /** the default output's level */
    volume: Writable<number | null>;
    muted: Writable<boolean>;
    /** the default input's level */
    mic_volume: Writable<number | null>;
    mic_muted: Writable<boolean>;
    /** apps playing */
    streams: Signal<AudioStream[]>;
    /** apps recording */
    recordings: Signal<AudioStream[]>;
    /** the highest level a write sets: `services.audio.max_volume` */
    max_volume: Signal<number>;
}

/** a live item of `svc.battery.devices` */
export interface Battery {
    /** UPower's D-Bus path */
    id: string;
    /** its model, or `null` */
    name: Signal<string | null>;
    /** 'battery' (a laptop's), 'mouse', 'keyboard', 'headset', ... */
    kind: Signal<string>;
    percent: Signal<number | null>;
    state: Signal<BatteryState>;
    /** UPower's icon name, or `null` */
    icon: Signal<string | null>;
}

export interface BatteryService {
    /** UPower's display device is a present laptop battery */
    available: Signal<boolean>;
    /** `null` without one */
    percent: Signal<number | null>;
    /** `null` without one */
    state: Signal<BatteryState | null>;
    /** running on the battery, AC unplugged */
    on_battery: Signal<boolean>;
    /** seconds; `null` when UPower doesn't know */
    time_to_empty: Signal<number | null>;
    /** seconds; `null` when UPower doesn't know */
    time_to_full: Signal<number | null>;
    /** watts; `null` when UPower doesn't know */
    rate: Signal<number | null>;
    /** laptop batteries first, then by kind; listed while UPower runs, laptop battery or not */
    devices: Signal<Battery[]>;
}

/** a live item of `svc.bluetooth.devices` */
export interface BluetoothDevice {
    /** its address, `'AA:BB:CC:DD:EE:FF'` */
    id: string;
    /** its alias: the name given it, else its own */
    name: Signal<string>;
    /** BlueZ's icon name, such as `'audio-headset'` */
    icon: Signal<string | null>;
    paired: Signal<boolean>;
    /** may connect on its own */
    trusted: Writable<boolean>;
    connected: Signal<boolean>;
    /** a connect, disconnect or pair from the bar is under way */
    busy: Signal<boolean>;
    /** percent, where the device reports it */
    battery: Signal<number | null>;
    /** resolves once connected */
    connect_device: () => Promise<void>;
    disconnect_device: () => Promise<void>;
    /** pairs and trusts it; a code to confirm needs an agent (such as blueman's) running */
    pair: () => Promise<void>;
    /** removes it and its pairing */
    forget: () => Promise<void>;
}

export interface BluetoothService {
    /** there is an adapter */
    available: Signal<boolean>;
    /** the adapter is on */
    powered: Writable<boolean>;
    /** the adapter is scanning, for whoever asked */
    discovering: Signal<boolean>;
    /**
     * paired, connected, and named ones a scan found: connected first, then paired, then by name
     */
    devices: Signal<BluetoothDevice[]>;
    /** scans while the adapter is on, until the current owner goes */
    hold: (intent: 'discovery') => void;
}

/** a live item of `svc.brightness.displays` */
export interface BrightnessDisplay {
    /** 'backlight:<name>' or 'ddc:<bus>' */
    id: string;
    /** 'Built-in display', or the monitor's model */
    name: Signal<string>;
    kind: Signal<'backlight' | 'ddc'>;
    /** 0–100; `null` until a monitor's first read */
    level: Writable<number | null>;
    /** the connector it shows on, or `null` */
    output: Signal<string | null>;
}

export interface BrightnessService {
    /** there is a display to set */
    available: Signal<boolean>;
    /** the first display's: the backlight, else the first monitor */
    level: Writable<number | null>;
    /** backlights first, then monitors by bus */
    displays: Signal<BrightnessDisplay[]>;
    /** reads DDC/CI monitors every 2 s rather than 30 s until the current owner goes */
    hold: (intent: 'live') => void;
}

/** pending until the first answer */
export interface LocationService {
    /** `false`: no source knows where the machine is */
    available: Signal<boolean>;
    /** degrees; `null` without a location */
    latitude: Signal<number | null>;
    /** degrees; `null` without a location */
    longitude: Signal<number | null>;
    /** metres; `null` for the time zone's */
    accuracy: Signal<number | null>;
    /** 'time_zone' is its principal city; `null` without one */
    source: Signal<'geoclue' | 'time_zone' | null>;
}

/** a live item of `svc.media.players`: an MPRIS player */
export interface MediaPlayer {
    /** its bus name */
    id: string;
    /** its own name for itself (`'Spotify'`) */
    name: Signal<string>;
    /** its desktop entry, for `bar.icon.app` */
    app_id: Signal<string | null>;
    status: Signal<'playing' | 'paused' | 'stopped'>;
    title: Signal<string | null>;
    /** the artists, joined */
    artist: Signal<string | null>;
    album: Signal<string | null>;
    /** a `file://` or `https://` URL, for `w.image` */
    art_url: Signal<string | null>;
    /** seconds; `null` for a stream with no end */
    length: Signal<number | null>;
    /** percent; `null` when the player has none */
    volume: Writable<number | null>;
    /** `null` when the player can't */
    shuffle: Writable<boolean | null>;
    /** `null` when the player can't */
    repeat: Writable<'none' | 'track' | 'playlist' | null>;
    /** the playback speed, 1 for normal */
    rate: Signal<number>;
    can: Signal<MediaCan>;
    play: () => void;
    pause: () => void;
    play_pause: () => void;
    stop: () => void;
    next: () => void;
    previous: () => void;
    raise: () => void;
}

export interface MediaService {
    /** the session bus answers */
    available: Signal<boolean>;
    /** by name */
    players: Signal<MediaPlayer[]>;
    /** the one that started playing last, kept while it plays or nothing else does */
    player: Signal<MediaPlayer | null>;
    /**
     * seconds into the current player's track, counted on while it plays; `null` until read.
     * Setting it seeks
     */
    position: Writable<number | null>;
    /** controls act on the current player */
    play: () => void;
    pause: () => void;
    play_pause: () => void;
    stop: () => void;
    next: () => void;
    previous: () => void;
    raise: () => void;
}

export interface PowerService {
    /** logind runs */
    available: Signal<boolean>;
    /** 'power-saver', 'balanced', 'performance'; `null` without power-profiles-daemon */
    profile: Writable<string | null>;
    /** the profiles offered, saver to performance */
    profiles: Signal<string[]>;
    /** why performance is held back, or `null` */
    degraded: Signal<string | null>;
    /** what logind allows */
    can: Signal<{ suspend: boolean; hibernate: boolean; reboot: boolean; power_off: boolean }>;
    /** the session is kept from idling (needs `bar.caps.stay_awake`) */
    stay_awake: Writable<boolean>;
    /** locks the session (its locker answers logind) */
    lock: () => Promise<void>;
    suspend: () => Promise<void>;
    hibernate: () => Promise<void>;
    reboot: () => Promise<void>;
    power_off: () => Promise<void>;
}

/** a live item of `svc.network.links`: an active connection */
export interface NetworkLink {
    /** its D-Bus path */
    id: string;
    kind: Signal<LinkKind>;
    /** the profile's name (for Wi-Fi, usually the SSID) */
    name: Signal<string>;
    /** its interface, or `null` */
    device: Signal<string | null>;
    /** Wi-Fi signal percent; `null` otherwise */
    strength: Signal<number | null>;
    /** CIDRs */
    addresses: Signal<string[]>;
    gateway: Signal<string | null>;
    dns: Signal<string[]>;
    /** the device's MAC, or `null` */
    hw_address: Signal<string | null>;
    deactivate: () => Promise<void>;
}

/** a live item of `svc.network.networks` */
export interface WifiNetwork {
    /** the SSID */
    id: string;
    ssid: Signal<string>;
    /** percent */
    strength: Signal<number | null>;
    security: Signal<'open' | 'wep' | 'wpa2' | 'wpa3' | 'enterprise'>;
    /** GHz */
    band: Signal<'2.4' | '5' | '6' | null>;
    active: Signal<boolean>;
    /** a saved profile exists */
    known: Signal<boolean>;
    /** resolves once connected; rejects with the reason ("needs a password", "couldn't connect") */
    join: (opts?: { password?: string }) => Promise<void>;
    /** deletes its saved profiles, disconnecting it if connected; rejects "not saved" */
    forget: () => Promise<void>;
}

/** a live item of `svc.network.connections` */
export interface NetworkProfile {
    /** its UUID */
    id: string;
    name: Signal<string>;
    kind: Signal<LinkKind>;
    active: Signal<boolean>;
    /** resolves once up */
    activate: () => Promise<void>;
    deactivate: () => Promise<void>;
}

export interface NetworkService {
    /** NetworkManager runs */
    available: Signal<boolean>;
    state: Signal<'connected' | 'connecting' | 'disconnected' | 'asleep'>;
    connectivity: Signal<'full' | 'limited' | 'portal' | 'none' | 'unknown'>;
    /** the primary first */
    links: Signal<NetworkLink[]>;
    /** the link carrying the default route */
    primary: Signal<NetworkLink | null>;
    has_wifi: Signal<boolean>;
    /** the Wi-Fi radio */
    wifi_enabled: Writable<boolean>;
    /** the saved profiles, by name */
    connections: Signal<NetworkProfile[]>;
    /** scanned while read: active first, then by strength */
    networks: Signal<WifiNetwork[]>;
    /** the primary link's bytes per second, counted while read; `null` until counted */
    rx_rate: Signal<number | null>;
    tx_rate: Signal<number | null>;
    /** resolves when the results are in */
    scan: () => Promise<void>;
}

/** a live item of `svc.sensors.readings` */
export interface SensorReading {
    /** `<chip>/<input>`: `k10temp/temp1`; `nvme@nvme1/temp1` when two chips share a name */
    id: string;
    /** the driver's name: `k10temp`, `amdgpu`, `nvme` */
    chip: Signal<string>;
    /** the driver's label (`Tctl`), else the input (`temp1`) */
    label: Signal<string>;
    kind: Signal<SensorKind>;
    /** °C, rpm, V, A or W */
    value: Signal<number>;
    /** the driver's maximum (a power's cap); `null` when unset */
    high: Signal<number | null>;
    /** where the hardware shuts down or throttles; `null` when unset */
    critical: Signal<number | null>;
}

/** the hardware's own sensors, from hwmon */
export interface SensorsService {
    /** any reading at all */
    available: Signal<boolean>;
    /** chips by name, each chip's by kind then number */
    readings: Signal<SensorReading[]>;
    /**
     * the CPU's temperature reading: `services.sensors.temperature`'s, else the first known CPU
     * driver's
     */
    cpu: Signal<SensorReading | null>;
    /** `cpu`'s value, °C */
    temperature: Signal<number | null>;
}

/** a live record: each key a signal; bytes, `null` until read */
export interface SystemMemory {
    total: Signal<number | null>;
    /** what isn't available */
    used: Signal<number | null>;
    /** what programs can still have, cache included */
    available: Signal<number | null>;
    /** the page cache and buffers */
    cached: Signal<number | null>;
    /** `used` of `total`, 0–100 */
    percent: Signal<number | null>;
}

/** a live record: each key a signal; bytes, `null` until read */
export interface SystemSwap {
    /** 0 without swap */
    total: Signal<number | null>;
    used: Signal<number | null>;
    /** `null` without swap */
    percent: Signal<number | null>;
}

/** a live item of `svc.system.cores` */
export interface SystemCore {
    /** `cpu0`, `cpu1`, ...: the core's number, offline ones skipped */
    id: string;
    /** percent over the last reading */
    usage: Signal<number | null>;
    /** Hz; `null` without cpufreq (most VMs) */
    frequency: Signal<number | null>;
}

/** a live item of `svc.system.disks`: a mounted block device */
export interface SystemDisk {
    /** its mount path */
    id: string;
    mount: Signal<string>;
    /** `/dev/nvme0n1p3` */
    device: Signal<string>;
    /** `ext4`, `btrfs`, ... */
    fs: Signal<string>;
    /** bytes */
    total: Signal<number>;
    /** bytes */
    used: Signal<number>;
    /** bytes an unprivileged program can still write */
    available: Signal<number>;
    /** `used` of what's usable (the root reserve left out) */
    percent: Signal<number | null>;
}

/** a live item of `svc.system.processes` */
export interface SystemProcess {
    /** its pid */
    id: number;
    /** the kernel's name for it (15 characters at most) */
    name: Signal<string>;
    /** percent of one core over the last reading: 200 is two cores */
    cpu: Signal<number>;
    /** resident bytes */
    memory: Signal<number>;
    /** of the machine's memory */
    memory_percent: Signal<number | null>;
}

/** the machine's load, from /proc */
export interface SystemService {
    /** /proc/stat could be read */
    available: Signal<boolean>;
    /** percent of all cores; `null` until two readings */
    cpu: Signal<number | null>;
    /**
     * the last 60 `cpu` readings, oldest first; cleared when reading starts after every feed
     * stopped
     */
    cpu_history: Signal<number[]>;
    /** `AMD Ryzen 7 3700X 8-Core Processor`; `null` on ARM, whose kernels name no CPU */
    cpu_model: Signal<string | null>;
    /** online cores */
    threads: Signal<number | null>;
    memory: SystemMemory;
    swap: SystemSwap;
    /** the 1, 5 and 15 minute load averages */
    load: Signal<number[] | null>;
    /** seconds since boot */
    uptime: Signal<number | null>;
    /** seconds between readings: `services.system.interval`, else 2 */
    interval: Signal<number>;
    /** by number */
    cores: Signal<SystemCore[]>;
    /** the cores' average clock, Hz */
    cpu_frequency: Signal<number | null>;
    /** by mount path; read every 30 s */
    disks: Signal<SystemDisk[]>;
    /** the five busiest on the CPU, most first; scanned only while read */
    processes: Signal<SystemProcess[]>;
}

/** a live item of `svc.tray.items`: an app's StatusNotifierItem */
export interface TrayItem {
    /** its bus name and object path */
    id: string;
    /** the app's own name for it (SNI's `Id`: `'steam'`) */
    sni_id: Signal<string | null>;
    /** its title, else its `sni_id` */
    title: Signal<string | null>;
    /** a theme icon name or a file (pixels are written out as PNG files) */
    icon: Signal<string | null>;
    status: Signal<'active' | 'passive' | 'attention'>;
    /** plain text */
    tooltip: Signal<string | null>;
    has_menu: Signal<boolean>;
    /** a click should open the menu rather than activate it */
    menu_only: Signal<boolean>;
    /**
     * its primary action; `false` when it has none (libappindicator's apps), whose click means the
     * menu
     */
    activate: () => Promise<boolean>;
    secondary_activate: () => void;
    scroll: (dir: 'up' | 'down' | 'left' | 'right') => void;
    /** the entries of its menu, or under the entry `parent`, after letting the app fill them */
    menu: (parent?: number) => Promise<TrayMenuEntry[]>;
    click_menu: (entry_id: number) => void;
}

export interface TrayService {
    /** the bar is registered as a StatusNotifierHost */
    available: Signal<boolean>;
    /** in order of registration */
    items: Signal<TrayItem[]>;
}

export interface BuiltinServices {
    compositor: CompositorService;
    audio: AudioService;
    battery: BatteryService;
    bluetooth: BluetoothService;
    brightness: BrightnessService;
    location: LocationService;
    media: MediaService;
    power: PowerService;
    network: NetworkService;
    sensors: SensorsService;
    system: SystemService;
    tray: TrayService;
}
