// `w.quick_settings` (builtins.md): a gear whose dropdown (`bar.dropdowns.quick_settings`) holds
// the everyday switches and sliders, built from the other built-ins' parts: tiles for Wi-Fi (its
// chevron unfolding the networks in range), do not disturb and stay awake, the output's volume,
// the displays' brightness and the power profile. Each part is hidden while its service can't
// fill it. Bluetooth joins the tiles with its service (#93).

import { icon, state, w } from '../index.js';
import { brightness_list } from './brightness.js';
import { chevron, mixer } from './mixer.js';
import { carrier, link_icon } from './network.js';
import { profile_choices } from './power_profile.js';
import { service_of } from './source.js';
import { wifi_networks } from './wifi_networks.js';

/**
 * @typedef {import('../svc.js').Services} Services
 * @typedef {import('../svc.js').NetworkService} NetworkService
 *
 * @typedef {object} PanelOptions
 * @property {Partial<Services>} [source] services in place of `svc`'s, by name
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
            dropdown: w.dropdown(() => quick_settings_panel({ source }), {
                class: 'quick_settings',
            }),
        });
    },
});

/**
 * The panel's content: the tiles, then the sliders, then the power profile. Built per open, so
 * what only an open dropdown needs (the displays' live reads) runs only while it shows.
 * `bar.dropdowns.quick_settings`.
 *
 * @param {PanelOptions} [options]
 */
export function quick_settings_panel({ source = {} } = {}) {
    const power = service_of(source.power, 'power');
    const network = service_of(source.network, 'network');
    const networks_shown = state(false);
    return w.column(
        [
            w.header('Quick settings', { icon: icon.settings }),
            tiles(source, networks_shown),
            // Built only while unfolded, so the networks feed scans only then.
            network && w.show(networks_shown, () => wifi_networks({ source: network })),
            w.section('Sound', [mixer({ source: source.audio, streams: false, inputs: false })]),
            w.section('Display', [brightness_list({ source: source.brightness })]),
            power && w.section('Power', [profile_choices({ source: power })]),
        ].filter((part) => part !== null),
        { class: 'quick_settings', spacing: 8, min_width: 320 },
    );
}

/**
 * The on-off tiles, two to a line, each hidden while its service can't switch it.
 *
 * @param {Partial<Services>} source
 * @param {import('../signal.js').State<boolean>} networks_shown the Wi-Fi tile's chevron
 */
function tiles(source, networks_shown) {
    const network = service_of(source.network, 'network');
    const notifications = service_of(source.notifications, 'notifications');
    const power = service_of(source.power, 'power', ['stay_awake']);
    return w.flow(
        [
            network && wifi_tile(network, networks_shown),
            notifications &&
                w.toggle(notifications.dnd, {
                    icons: [icon.bell, icon.bell_off],
                    label: 'Do not disturb',
                    hexpand: true,
                    visible: () => notifications.can.get().dnd,
                    tooltip: 'Do not disturb',
                }),
            power &&
                w.toggle(power.stay_awake, {
                    icons: [icon.stay_awake_off, icon.stay_awake_on],
                    label: 'Stay awake',
                    hexpand: true,
                    tooltip: 'Stay awake',
                }),
        ].filter((tile) => tile !== null),
        // A flow, not a grid: a hidden tile leaves no gap.
        { max_per_line: 2, spacing: 8, class: 'tiles' },
    );
}

/**
 * The Wi-Fi switch, its icon the connection's signal, and a chevron that unfolds the networks in
 * range under the tiles; the chevron shows while the radio is on.
 *
 * @param {NetworkService} network
 * @param {import('../signal.js').State<boolean>} shown
 */
function wifi_tile(network, shown) {
    const radio = () => network.wifi_enabled.get();
    return w.row(
        [
            w.toggle(network.wifi_enabled, {
                icons: [icon.wifi_off, () => link_icon(carrier(network), false)],
                label: 'Wi-Fi',
                hexpand: true,
                tooltip: () => (radio() ? 'Turn Wi-Fi off' : 'Turn Wi-Fi on'),
            }),
            chevron(shown, radio, 'networks'),
        ],
        { class: 'wifi', spacing: 4, hexpand: true, visible: network.has_wifi },
    );
}
