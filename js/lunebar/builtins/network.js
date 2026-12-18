// `w.network` (builtins.md): the connection on the bar as an icon: the Wi-Fi signal, the cable,
// offline or Wi-Fi off, with a lock while a VPN is up; the name (SSID or profile) with `label:
// true` or a `format`, and in the tooltip. A click opens the details and the networks around
// (network_details.js). Hidden while NetworkManager isn't running.

import { check, format, icon, w } from '../index.js';
import { network_details } from './network_details.js';
import { service_of, service_with } from './source.js';

/**
 * @typedef {import('../svc.js').NetworkService} NetworkService
 * @typedef {import('../svc.js').NetworkLink} NetworkLink
 */

/** @param {unknown} v */
export const command_or_null = (v) =>
    v === null || check.command(v) === null
        ? null
        : "a command like ['nm-connection-editor'], or null";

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

/**
 * Whether there's a Wi-Fi radio, and it's on.
 *
 * @param {NetworkService} n
 */
export function wifi_on(n) {
    return n.has_wifi.get() && n.wifi_enabled.get();
}

/**
 * Whether there's a Wi-Fi radio, and it's off.
 *
 * @param {NetworkService} n
 */
export function wifi_off(n) {
    return n.has_wifi.get() && !n.wifi_enabled.get();
}

/**
 * The link the traffic goes over: the first that isn't a VPN (a VPN rides on it), or null.
 *
 * @param {NetworkService} n
 * @returns {NetworkLink | null}
 */
export function carrier(n) {
    const links = /** @type {NetworkLink[]} */ (n.links.get());
    return links.find((l) => l.kind.get() !== 'vpn') ?? null;
}

/**
 * What there is with no link: "Connecting…", "Wi-Fi off" or "Offline".
 *
 * @param {NetworkService} n
 */
function unlinked(n) {
    if (n.state.get() === 'connecting') return 'Connecting…';
    return wifi_off(n) ? 'Wi-Fi off' : 'Offline';
}

/** @param {NetworkService} n */
function has_vpn(n) {
    return /** @type {NetworkLink[]} */ (n.links.get()).some((l) => l.kind.get() === 'vpn');
}

/**
 * Connectivity short of the internet; `unknown` (NetworkManager doesn't check) isn't.
 *
 * @param {string} connectivity
 */
function limited(connectivity) {
    return connectivity === 'limited' || connectivity === 'portal' || connectivity === 'none';
}

/**
 * The link's icon: the Wi-Fi signal, the port, or offline / Wi-Fi off. With a VPN up, the same
 * with a lock drawn in.
 *
 * @param {NetworkLink | null} link
 * @param {boolean} off
 * @param {boolean} [vpn]
 */
export function link_icon(link, off, vpn = false) {
    if (link?.kind.get() === 'wifi') return icon.wifi(link.strength.get(), { lock: vpn });
    if (link) return vpn ? icon.ethernet_lock : icon.ethernet;
    return off ? icon.wifi_off : icon.network_offline;
}

/**
 * "Wi-Fi · Home · signal 64%", "Ethernet · Wired connection 1", "Offline", "Wi-Fi off", with the
 * VPN and limited connectivity after.
 *
 * @param {NetworkService} n
 */
export function summary(n) {
    const link = carrier(n);
    if (!link) return unlinked(n);
    const name = link.name.get();
    const parts =
        link.kind.get() === 'wifi'
            ? ['Wi-Fi', name, `signal ${format.percent(link.strength.get())}`]
            : [link.kind.get() === 'ethernet' ? 'Ethernet' : 'Connected', name];
    const vpn = /** @type {NetworkLink[]} */ (n.links.get()).find((l) => l.kind.get() === 'vpn');
    if (vpn) parts.push(`VPN ${vpn.name.get()}`);
    const connectivity = n.connectivity.get();
    if (connectivity === 'portal') parts.push('sign-in needed');
    else if (limited(connectivity)) parts.push('no internet');
    return parts.join(' · ');
}
