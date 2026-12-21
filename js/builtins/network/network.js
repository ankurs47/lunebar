// `w.network` (builtins.md): the connection on the bar as an icon: the Wi-Fi signal, the cable,
// offline or Wi-Fi off, with a lock while a VPN is up; the name (SSID or profile) with `label:
// true` or a `format`, and in the tooltip. A click opens the details and the networks around
// (network_details.js). Hidden while NetworkManager isn't running.

import { check, w } from '../../lunebar/api.js';
import { command_or_null, service_of, service_with } from '../source.js';
import { network_details } from './details.js';
import { carrier, has_vpn, limited, link_icon, summary, unlinked, wifi_off } from './shared.js';

/**
 * @typedef {import('../../lunebar/services/svc.js').NetworkService} NetworkService
 * @typedef {import('../../lunebar/services/svc.js').NetworkLink} NetworkLink
 */

/** `w.network({ label, max_chars, format, editor, source })`. */
export const network = w.define('network', {
    options: {
        label: check.boolean,
        max_chars: check.number,
        format: check.callback,
        editor: command_or_null,
        source: service_with('links'),
    },
    fixed: ['label', 'max_chars', 'format', 'editor', 'source'],
    render(_, { label: labelled = false, max_chars = 20, format: text_of, editor, source }) {
        const n = /** @type {NetworkService} */ (service_of(source, 'network'));
        const link = () => carrier(n);
        // Connecting with no link yet: not offline or off, and said apart from them.
        const connecting = () => link() === null && n.state.get() === 'connecting';
        const off = () => wifi_off(n) && link() === null && !connecting();
        const name = () => {
            const l = link();
            if (l) return text_of ? String(text_of(l)) : l.name.get();
            return unlinked(n);
        };
        const classes = {
            wifi: () => link()?.kind.get() === 'wifi',
            ethernet: () => link()?.kind.get() === 'ethernet',
            vpn: () => has_vpn(n),
            disconnected: () => link() === null && !connecting(),
            connecting,
            limited: () => link() !== null && limited(n.connectivity.get()),
            off,
        };
        // A VPN swaps in an icon with the lock drawn in, so the widget, and a dropdown open under
        // it, keep their width as a VPN comes and goes.
        const parts = [
            w.icon(() => link_icon(link(), off(), has_vpn(n)), {
                // Short of the internet, the signal turns caution; connecting reads info.
                tone: () => {
                    if (connecting()) return 'info';
                    return link() !== null && limited(n.connectivity.get()) ? 'warning' : null;
                },
            }),
        ];
        // A `format` asks for text, as `w.battery`'s does.
        if (labelled || text_of) parts.push(w.label(name, { class: 'name', max_chars }));
        return w.row(parts, {
            class: classes,
            // Offline, or the radio off, reads quiet.
            emphasis: () => (link() === null && !connecting() ? 'muted' : null),
            visible: n.available,
            tooltip: {
                title: () => summary(n),
                hints: { click: 'see the connection and networks around' },
            },
            dropdown: w.dropdown(() => network_details({ source, editor })),
        });
    },
});
