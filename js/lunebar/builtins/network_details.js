// The network dropdown (builtins.md, `w.network`; `bar.dropdowns.network`): a panel whose header
// has the connection and the Wi-Fi switch, then its parts, each in its own file and also exported
// for a config's own panel (`network_connection`, `vpn_profiles`, `wifi_networks`), then the
// editor button in the footer. Built per open.
import { icon, w } from '../index.js';
import { carrier, link_icon } from './network.js';
import { network_connection } from './network_connection.js';
import { service_of } from './source.js';
import { vpn_profiles } from './vpn_profiles.js';
import { wifi_networks } from './wifi_networks.js';

/**
 * @typedef {import('../svc.js').NetworkService} NetworkService
 *
 * @typedef {object} DetailsOptions
 * @property {NetworkService} [source] a service in place of `svc.network`
 * @property {string[] | null} [editor] the editor button's command; `null` drops the button
 */

const EDITOR = ['nm-connection-editor'];

/**
 * The dropdown's content.
 *
 * @param {DetailsOptions} [options]
 */
export function network_details({ source, editor = EDITOR } = {}) {
    const n = /** @type {NetworkService} */ (service_of(source, 'network'));
    const link = () => carrier(n);
    const off = () => n.has_wifi.get() && !n.wifi_enabled.get();
    return w.panel({
        class: 'network_details',
        tone: 'info',
        title: () => link()?.name.get() ?? (off() ? 'Wi-Fi off' : 'Not connected'),
        icon: () => link_icon(link(), off() && link() === null),
        actions: [wifi_switch(n)],
        body: [network_connection({ source }), vpn_profiles({ source }), wifi_networks({ source })],
        ...(editor ? { footer: settings_button(editor) } : {}),
    });
}

/**
 * The Wi-Fi switch, which writes the radio's field.
 *
 * @param {NetworkService} n
 */
function wifi_switch(n) {
    return w.switch(n.wifi_enabled, {
        valign: 'center',
        visible: n.has_wifi,
        tooltip: () => (n.wifi_enabled.get() ? 'Turn Wi-Fi off' : 'Turn Wi-Fi on'),
    });
}

/**
 * The button that opens the connection editor; a command click closes the dropdown.
 *
 * @param {string[]} editor
 */
function settings_button(editor) {
    return w.button([w.icon(icon.settings), 'Network settings'], {
        class: 'editor',
        halign: 'end',
        emphasis: 'dim',
        on_click: editor,
    });
}
