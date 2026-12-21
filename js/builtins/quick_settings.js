// `w.quick_settings` (builtins.md): a gear whose dropdown (`bar.dropdowns.quick_settings`) holds
// the everyday switches and sliders, built from the other built-ins' parts: tiles for Wi-Fi and
// Bluetooth (each chevron opening a drawer right under their line: the networks in range, or the devices
// and the search for nearby ones; one drawer at a time), do not disturb and stay awake, then the
// output's volume, the displays' brightness and the power profile in sections. Each part is hidden
// while its service can't fill it.

import { after, effect, icon, state, w } from '../lunebar/api.js';
import { bluetooth_devices, bluetooth_nearby } from './bluetooth/devices.js';
import { connected } from './bluetooth/shared.js';
import { brightness_list } from './brightness.js';
import { chevron, mixer } from './mixer.js';
import { wifi_on } from './network/shared.js';
import { wifi_networks } from './network/wifi.js';
import { profile_choices } from './power_profile.js';
import { service_of } from './source.js';

/**
 * @typedef {import('../lunebar/services/svc.js').Services} Services
 * @typedef {import('../lunebar/services/svc.js').NetworkService} NetworkService
 * @typedef {import('../lunebar/services/svc.js').NetworkLink} NetworkLink
 * @typedef {import('../lunebar/services/svc.js').BluetoothService} BluetoothService
 * @typedef {import('../lunebar/reactive/signal.js').Signal} Signal
 * @typedef {import('../lunebar/reactive/signal.js').State<string | null>} Drawer the open drawer's name, or null
 *
 * @typedef {object} PanelOptions
 * @property {Partial<Services>} [source] services in place of `svc`'s, by name
 *
 * @typedef {object} TileOptions
 * @property {[unknown, unknown]} icons off and on, each an icon or a function giving one
 * @property {string} label also its tooltip's, which says its state
 * @property {() => string} [note] its second line: what it's on for, else 'Off'
 * @property {() => number} [span] its columns in the tiles' grid
 * @property {{ name: string, what: string, open: Drawer, available: () => boolean }} [drawer] a
 *   chevron opening the drawer `name` (holding `what`, for its tooltip), shown while `available`
 *
 * @typedef {object} TileEntry
 * @property {Signal} active writable
 * @property {() => boolean} shows
 * @property {TileOptions} options
 */

/** How long a drawer takes to slide open or shut, in seconds. */
const SLIDE = 0.2;

/** @param {unknown} v */
const source_option = (v) =>
    typeof v === 'object' && v !== null && !Array.isArray(v) ? null : 'an object of services';

/** `w.quick_settings({ source })`. */
export const quick_settings = w.define('quick_settings', {
    options: { source: source_option },
    fixed: ['source'],
    render(_, { source }) {
        return w.icon(icon.settings, {
            tooltip: 'Quick settings',
            dropdown: w.dropdown(() => quick_settings_panel({ source })),
        });
    },
});

/**
 * The panel's content: the tiles and the open drawer, then the sections. Built per open, so what
 * only an open dropdown needs (the displays' live reads, a drawer's scans) runs only while it shows.
 * `bar.dropdowns.quick_settings`.
 *
 * @param {PanelOptions} [options]
 */
export function quick_settings_panel({ source = {} } = {}) {
    const s = services(source);
    /** @type {Drawer} */
    const drawer = state(/** @type {string | null} */ (null));
    const sound = mixer({ source: s.audio, streams: false, inputs: false, flat: true });
    return w.panel({
        class: 'quick_settings',
        title: 'Quick settings',
        icon: icon.settings,
        body: [
            tiles(s, drawer),
            w.section('Sound', [sound]),
            w.section('Display', [brightness_list({ source: s.brightness })]),
            w.section('Power', [profile_choices({ source: s.power })]),
        ].filter((part) => part !== null),
        empty: {
            icon: icon.settings,
            title: 'Nothing to set',
            note: 'No network, Bluetooth, sound, display or power service is available',
        },
    });
}

/**
 * The services the panel shows, each looked up once: `source`'s, else `svc`'s. Stay awake's is
 * null without `bar.caps.stay_awake`.
 *
 * @param {Partial<Services>} source
 */
function services(source) {
    return {
        network: service_of(source.network, 'network'),
        bluetooth: service_of(source.bluetooth, 'bluetooth'),
        notifications: service_of(source.notifications, 'notifications'),
        audio: service_of(source.audio, 'audio') ?? undefined,
        brightness: service_of(source.brightness, 'brightness') ?? undefined,
        power: service_of(source.power, 'power') ?? undefined,
        stay_awake: service_of(source.power, 'power', ['stay_awake']),
    };
}

/**
 * Closes the drawer `name` if it's the open one.
 *
 * @param {Drawer} drawer
 * @param {string} name
 */
function close(drawer, name) {
    if (drawer.peek() === name) drawer.set(null);
}

/**
 * Closes the drawer `name` once its radio is off, however it was turned off, so turning it back on
 * doesn't bring the drawer back. Set from a timer, as an effect can't set a signal.
 *
 * @param {Drawer} drawer
 * @param {string} name
 * @param {() => boolean} available
 */
function close_when_off(drawer, name, available) {
    effect(() => {
        if (!available() && drawer.get() === name) after(0, () => close(drawer, name));
    });
}

/**
 * Whether the drawer `name` shows: open, and its tile `available` (a radio that's on).
 *
 * @param {Drawer} drawer
 * @param {string} name
 * @param {() => boolean} available
 */
function is_open(drawer, name, available) {
    return drawer.get() === name && available();
}

/**
 * The on-off tiles, two to a line in equal columns, each built only while its service can switch
 * it; hidden as a whole while none shows. The radios' line comes first, the open drawer across the
 * grid right under it, then the other switches. In each group an odd last tile takes its whole
 * line, so no cell stands empty beside it and the drawer always starts a line of its own.
 *
 * @param {ReturnType<typeof services>} s
 * @param {Drawer} drawer
 */
function tiles(s, drawer) {
    const radios = radio_entries(s, drawer);
    const switches = switch_entries(s);
    const any = () => [...radios, ...switches].some((e) => e.shows());
    // Its spacing is the CSS's (--tile-gap).
    return w.grid([...tile_cells(radios), ...drawers(s, drawer), ...tile_cells(switches)], {
        columns: 2,
        homogeneous: true,
        class: 'tiles',
        visible: any,
    });
}

/**
 * A group's tiles, each built while it shows, an odd last one across both columns.
 *
 * @param {TileEntry[]} entries
 */
function tile_cells(entries) {
    const span = (/** @type {TileEntry} */ entry) => () => {
        const shown = entries.filter((e) => e.shows());
        return shown.length % 2 === 1 && shown.at(-1) === entry ? 2 : 1;
    };
    return entries.map((e) =>
        w.show(e.shows, () => tile(e.active, { ...e.options, span: span(e) })),
    );
}

/**
 * The drawers, `.drawer`, each across the grid, built only while open and its radio on, so the
 * networks feed and the devices search scan only then.
 *
 * @param {ReturnType<typeof services>} s
 * @param {Drawer} drawer
 */
function drawers({ network, bluetooth }, drawer) {
    if (network) close_when_off(drawer, 'wifi', () => wifi_on(network));
    if (bluetooth) close_when_off(drawer, 'bluetooth', () => bluetooth_on(bluetooth));
    return [
        network &&
            sliding(
                () => is_open(drawer, 'wifi', () => wifi_on(network)),
                () => [wifi_networks({ source: network })],
            ),
        bluetooth &&
            sliding(
                () => is_open(drawer, 'bluetooth', () => bluetooth_on(bluetooth)),
                () => [
                    bluetooth_devices({ source: bluetooth }),
                    bluetooth_nearby({ source: bluetooth }),
                ],
            ),
    ].filter((d) => d !== null);
}

/**
 * A drawer, `.drawer`, across the grid: it slides down as it opens and up as it closes. Its parts
 * are built as it opens and freed once it has slid shut, so what they run (a scan) runs only
 * then; while shut it's hidden, so the grid spaces no empty line for it.
 *
 * @param {() => boolean} open
 * @param {() => import('../lunebar/widgets/runtime/blueprint.js').Children} parts
 */
function sliding(open, parts) {
    const built = state(false);
    // Revealed a tick after it's built and shown: a revealer told to reveal before it's mapped
    // snaps open instead of sliding.
    const revealed = state(false);
    // Set from timers, as an effect can't set a signal; each run's timers go with the next run,
    // so reopening while it slides shut cancels the pending free.
    effect(() => {
        if (open()) {
            after(0, () => {
                built.set(true);
                after(0, () => revealed.set(true));
            });
        } else if (built.peek()) {
            after(SLIDE, () => {
                revealed.set(false);
                built.set(false);
            });
        }
    });
    return w.revealer(
        () => revealed.get() && open(),
        w.show(built, () => w.column(parts(), { gap: 'sm' })),
        { transition: 'slide_down', duration: SLIDE, class: 'drawer', span: 2, visible: built },
    );
}

/**
 * The radios' tiles, each with a drawer.
 *
 * @param {ReturnType<typeof services>} s
 * @param {Drawer} drawer
 * @returns {TileEntry[]}
 */
function radio_entries({ network, bluetooth }, drawer) {
    /** @type {(TileEntry | null)[]} */
    const entries = [
        network && {
            active: network.wifi_enabled,
            shows: () => network.has_wifi.get(),
            options: {
                icons: [icon.wifi_off, () => wifi_icon(network)],
                label: 'Wi-Fi',
                note: () => wifi_note(network),
                drawer: {
                    name: 'wifi',
                    what: 'networks',
                    open: drawer,
                    available: () => wifi_on(network),
                },
            },
        },
        bluetooth && {
            active: bluetooth.powered,
            shows: () => bluetooth.available.get(),
            options: {
                icons: [icon.bluetooth_off, () => bluetooth_icon(bluetooth)],
                label: 'Bluetooth',
                note: () => bluetooth_note(bluetooth),
                drawer: {
                    name: 'bluetooth',
                    what: 'devices',
                    open: drawer,
                    available: () => bluetooth_on(bluetooth),
                },
            },
        },
    ];
    return entries.filter((e) => e !== null);
}

/**
 * The other switches' tiles.
 *
 * @param {ReturnType<typeof services>} s
 * @returns {TileEntry[]}
 */
function switch_entries({ notifications, stay_awake }) {
    /** @type {(TileEntry | null)[]} */
    const entries = [
        notifications && {
            active: notifications.dnd,
            shows: () => notifications.can.get().dnd,
            options: {
                icons: [icon.bell, icon.bell_off],
                label: 'Do not disturb',
                note: () => (notifications.dnd.get() ? 'Pop-ups silenced' : 'Off'),
            },
        },
        stay_awake && {
            active: stay_awake.stay_awake,
            shows: () => true,
            options: {
                icons: [icon.stay_awake_off, icon.stay_awake_on],
                label: 'Stay awake',
                note: () => (stay_awake.stay_awake.get() ? 'No idle lock or blanking' : 'Off'),
            },
        },
    ];
    return entries.filter((e) => e !== null);
}

/**
 * The Bluetooth tile's icon while on: connected or not.
 *
 * @param {BluetoothService} bluetooth
 */
function bluetooth_icon(bluetooth) {
    return connected(bluetooth).length > 0 ? icon.bluetooth_connected : icon.bluetooth;
}

/**
 * The Wi-Fi tile's second line: the network joined, else whether the radio is on.
 *
 * @param {NetworkService} network
 */
function wifi_note(network) {
    if (!network.wifi_enabled.get()) return 'Off';
    const links = /** @type {NetworkLink[]} */ (network.links.get());
    return links.find((l) => l.kind.get() === 'wifi')?.name.get() ?? 'Not connected';
}

/**
 * The Bluetooth tile's second line: the devices connected, else whether it's on.
 *
 * @param {BluetoothService} bluetooth
 */
function bluetooth_note(bluetooth) {
    if (!bluetooth.powered.get()) return 'Off';
    const names = connected(bluetooth).map((d) => d.name.get());
    return names.length > 0 ? names.join(', ') : 'Nothing connected';
}

/**
 * A tile's tooltip: its state now and what a click does.
 *
 * @param {string} label
 * @param {Signal} active
 */
function state_tooltip(label, active) {
    return () =>
        active.get()
            ? `${label} is on · Click to turn it off`
            : `${label} is off · Click to turn it on`;
}

/**
 * A tile, `.tile`: a switch with its icon and name, and with a drawer, a chevron after it that
 * opens the drawer (`.split`).
 *
 * @param {Signal} active writable
 * @param {TileOptions} options
 */
function tile(active, { icons, label, note, span, drawer }) {
    // Switching a drawer's tile off closes the drawer, so it doesn't open again when back on.
    const on_toggle = drawer
        ? (/** @type {boolean} */ next) => {
              if (!next) close(drawer.open, drawer.name);
              // Returned, so the toggle waits on a service's write and its failure is reported.
              return /** @type {import('../lunebar/reactive/signal.js').State<boolean>} writable, as the tile's is */ (
                  active
              ).set(next);
          }
        : undefined;
    const tooltip = state_tooltip(label, active);
    const parts = [w.toggle(active, { icons, label, note, tooltip, hexpand: true, on_toggle })];
    if (drawer) {
        const { name, what, open, available } = drawer;
        const shown = () => is_open(open, name, available);
        const flip = () => open.set(open.peek() === name ? null : name);
        // A short rule sets the chevron apart from the switch, shown with it.
        parts.push(
            w.separator({ orientation: 'vertical', class: 'divider', visible: available }),
            chevron(shown, flip, available, what),
        );
    }
    return w.row(parts, {
        class: ['tile', { split: Boolean(drawer), on: active }],
        gap: 'sm',
        hexpand: true,
        span,
    });
}

/**
 * Whether there's an adapter, and it's on.
 *
 * @param {BluetoothService} bluetooth
 */
function bluetooth_on(bluetooth) {
    return bluetooth.available.get() && bluetooth.powered.get();
}

/**
 * The Wi-Fi link's signal, whatever else is connected (Ethernet too); no bars while the radio is
 * on but joined to nothing.
 *
 * @param {NetworkService} network
 */
export function wifi_icon(network) {
    const links = /** @type {NetworkLink[]} */ (network.links.get());
    const wifi = links.find((l) => l.kind.get() === 'wifi');
    return icon.wifi(wifi?.strength.get() ?? 0);
}
