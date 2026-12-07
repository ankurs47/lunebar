// The network dropdown (builtins.md, `w.network`; `bar.dropdowns.network`): a header with the
// connection and the Wi-Fi switch, then its parts, each in its own file and also exported for a
// config's own panel (`network_connection`, `vpn_profiles`, `wifi_networks`), then the editor
// button. Built per open.
import { icon } from '../icons/icon.js';
import { spawn } from '../streams.js';
import { svc } from '../svc.js';
import { column, row } from '../widgets/box.js';
import { button } from '../widgets/button.js';
import { icon as icon_widget } from '../widgets/icon.js';
import { label } from '../widgets/label.js';
import { toggle_switch } from '../widgets/switch.js';
import { carrier, link_icon } from './network.js';
import { network_connection } from './network_connection.js';
import { vpn_profiles } from './vpn_profiles.js';
import { wifi_networks } from './wifi_networks.js';

/**
 * @typedef {import('../svc.js').NetworkService} NetworkService
 *
 * @typedef {object} DetailsOptions
 * @property {NetworkService} [source] a service in place of `svc.network`
 * @property {string[] | null} [editor] the editor button's command; `null` drops the button
 * @property {() => void} [on_launch] called before the editor starts: the dropdown closing
 */

const EDITOR = ['nm-connection-editor'];

/**
 * The dropdown's content.
 *
 * @param {DetailsOptions} [options]
 */
export function network_details({ source, editor = EDITOR, on_launch = () => {} } = {}) {
    const n = source ?? svc.network;
    const parts = [
        header(n),
        network_connection({ source }),
        vpn_profiles({ source }),
        wifi_networks({ source }),
    ];
    if (editor) parts.push(settings_button(editor, on_launch));
    return column(parts, { class: 'network_details' });
}

/**
 * The connection's icon and name, and the Wi-Fi switch.
 *
 * @param {NetworkService} n
 */
function header(n) {
    const link = () => carrier(n);
    const off = () => n.has_wifi.get() && !n.wifi_enabled.get();
    const title = () => link()?.name.get() ?? (off() ? 'Wi-Fi off' : 'Not connected');
    return row(
        [
            icon_widget(() => link_icon(link(), off() && link() === null)),
            label(title, { class: 'title', xalign: 0, hexpand: true, max_chars: 30 }),
            toggle_switch(n.wifi_enabled, {
                valign: 'center',
                visible: n.has_wifi,
                tooltip: () => (n.wifi_enabled.get() ? 'Turn Wi-Fi off' : 'Turn Wi-Fi on'),
                on_toggle: (/** @type {boolean} */ on) => n.wifi_enabled.set(on),
            }),
        ],
        { class: 'header' },
    );
}

/**
 * The button that opens the connection editor, after `on_launch` (the dropdown closing).
 *
 * @param {string[]} editor
 * @param {() => void} on_launch
 */
function settings_button(editor, on_launch) {
    const open = () => {
        on_launch();
        spawn(editor);
    };
    return button(row([icon_widget(icon.settings), label('Network settings')]), {
        class: 'editor',
        halign: 'end',
        on_click: open,
    });
}
