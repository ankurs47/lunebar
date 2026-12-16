// `w.quick_settings` (builtins.md): a gear whose dropdown (`bar.dropdowns.quick_settings`) holds
// the everyday switches and sliders, built from the other built-ins' parts: tiles for Wi-Fi and
// Bluetooth (each chevron opening a drawer under the tiles: the networks in range, or the devices
// and the search for nearby ones; one drawer at a time), do not disturb and stay awake, then the
// output's volume, the displays' brightness and the power profile in sections. Each part is hidden
// while its service can't fill it.

import { icon, state, w } from '../index.js';
import { connected } from './bluetooth.js';
import { bluetooth_devices, bluetooth_nearby } from './bluetooth_devices.js';
import { brightness_list } from './brightness.js';
import { chevron, mixer } from './mixer.js';
import { profile_choices } from './power_profile.js';
import { service_of } from './source.js';
import { wifi_networks } from './wifi_networks.js';

/**
 * @typedef {import('../svc.js').Services} Services
 * @typedef {import('../svc.js').NetworkService} NetworkService
 * @typedef {import('../svc.js').NetworkLink} NetworkLink
 * @typedef {import('../svc.js').BluetoothService} BluetoothService
 * @typedef {import('../signal.js').Signal} Signal
 * @typedef {import('../signal.js').State<string | null>} Drawer the open drawer's name, or null
 *
 * @typedef {object} PanelOptions
 * @property {Partial<Services>} [source] services in place of `svc`'s, by name
 *
 * @typedef {object} TileOptions
 * @property {[unknown, unknown]} icons off and on, each an icon or a function giving one
 * @property {string} label also its tooltip's, which says its state
 * @property {Signal | (() => boolean)} [visible]
 * @property {{ name: string, what: string, open: Drawer, available: () => boolean }} [drawer] a
 *   chevron opening the drawer `name` (holding `what`, for its tooltip), shown while `available`
 */

/** @param {unknown} v */
const source_option = (v) => (typeof v === 'object' && v !== null ? null : 'an object of services');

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
    const { network, bluetooth } = s;
    const sound = mixer({ source: s.audio, streams: false, inputs: false, flat: true });
    return w.panel({
        class: 'quick_settings',
        title: 'Quick settings',
        icon: icon.settings,
        body: [
            tiles(s, drawer),
            // Built only while open and the radio on, so the networks feed scans only then.
            network &&
                w.show(
                    () => is_open(drawer, 'wifi', () => radio_on(network)),
                    () => wifi_networks({ source: network }),
                ),
            // Each its own part of the body, spaced as sections are; built only while open, so
            // the search's scan runs only then.
            ...[bluetooth_devices, bluetooth_nearby].map(
                (part) =>
                    bluetooth &&
                    w.show(
                        () => is_open(drawer, 'bluetooth', () => bluetooth_on(bluetooth)),
                        () => part({ source: bluetooth }),
                    ),
            ),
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
 * The on-off tiles, two to a line and of one width, each hidden while its service can't switch
 * it; hidden as a whole while none shows.
 *
 * @param {ReturnType<typeof services>} s
 * @param {Drawer} drawer
 */
function tiles({ network, bluetooth, notifications, stay_awake }, drawer) {
    const any = () =>
        stay_awake !== null ||
        Boolean(network?.has_wifi.get()) ||
        Boolean(bluetooth?.available.get()) ||
        Boolean(notifications?.can.get().dnd);
    return w.flow(
        [
            network &&
                tile(network.wifi_enabled, {
                    icons: [icon.wifi_off, () => wifi_icon(network)],
                    label: 'Wi-Fi',
                    visible: network.has_wifi,
                    drawer: {
                        name: 'wifi',
                        what: 'networks',
                        open: drawer,
                        available: () => radio_on(network),
                    },
                }),
            bluetooth &&
                tile(bluetooth.powered, {
                    icons: [
                        icon.bluetooth_off,
                        () =>
                            connected(bluetooth).length > 0
                                ? icon.bluetooth_connected
                                : icon.bluetooth,
                    ],
                    label: 'Bluetooth',
                    visible: bluetooth.available,
                    drawer: {
                        name: 'bluetooth',
                        what: 'devices',
                        open: drawer,
                        available: () => bluetooth_on(bluetooth),
                    },
                }),
            notifications &&
                tile(notifications.dnd, {
                    icons: [icon.bell, icon.bell_off],
                    label: 'Do not disturb',
                    visible: () => notifications.can.get().dnd,
                }),
            stay_awake &&
                tile(stay_awake.stay_awake, {
                    icons: [icon.stay_awake_off, icon.stay_awake_on],
                    label: 'Stay awake',
                }),
        ].filter((t) => t !== null),
        // A flow, not a grid: a hidden tile leaves no gap. Its spacing is the CSS's (--tile-gap).
        { max_per_line: 2, homogeneous: true, class: 'tiles', visible: any },
    );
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
function tile(active, { icons, label, visible, drawer }) {
    // Switching a drawer's tile off closes the drawer, so it doesn't open again when back on.
    const on_toggle = drawer
        ? (/** @type {boolean} */ next) => {
              if (!next) close(drawer.open, drawer.name);
              // Returned, so the toggle waits on a service's write and its failure is reported.
              return /** @type {import('../signal.js').State<boolean>} writable, as the tile's is */ (
                  active
              ).set(next);
          }
        : undefined;
    const tooltip = state_tooltip(label, active);
    const parts = [w.toggle(active, { icons, label, tooltip, hexpand: true, on_toggle })];
    if (drawer) {
        const { name, what, open, available } = drawer;
        const shown = () => is_open(open, name, available);
        const flip = () => open.set(open.peek() === name ? null : name);
        parts.push(chevron(shown, flip, available, what));
    }
    return w.row(parts, {
        class: ['tile', { split: Boolean(drawer), on: active }],
        gap: 'sm',
        hexpand: true,
        visible,
    });
}

/**
 * Whether there's a Wi-Fi radio, and it's on.
 *
 * @param {NetworkService} network
 */
function radio_on(network) {
    return network.has_wifi.get() && network.wifi_enabled.get();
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
