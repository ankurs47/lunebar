// `w.network` (builtins.md): the connection on the bar as an icon: the Wi-Fi signal, the cable,
// offline or Wi-Fi off, with a lock while a VPN is up; the name (SSID or profile) with `label:
// true` or a `format`, and in the tooltip. A click opens the details and the networks around
// (network_details.js). Hidden while NetworkManager isn't running.
import { icon } from '../icons/icon.js';
import { plain } from '../service.js';
import { svc } from '../svc.js';
import { row } from '../widgets/box.js';
import { dropdown } from '../widgets/dropdown.js';
import { icon as icon_widget } from '../widgets/icon.js';
import { label } from '../widgets/label.js';
import { boolean, callback, fixed, number } from '../widgets/props.js';
import { builtin } from './builtin.js';
import { format_percent } from './mixer.js';
import { network_details } from './network_details.js';
import { escape_markup, service_with } from './windows.js';

/**
 * @typedef {import('../svc.js').NetworkService} NetworkService
 * @typedef {import('../svc.js').NetworkLink} NetworkLink
 */

/** @type {import('../widgets/props.js').Check} */
export const command_or_null = (v) =>
    v === null || (Array.isArray(v) && v.length > 0 && v.every((a) => typeof a === 'string'))
        ? null
        : "a command as a list of strings, such as ['nm-connection-editor'], or null";

/** `w.network({ label, max_chars, format, editor, source })`. */
export const network = builtin({
    type: 'network',
    options: {
        label: fixed(boolean),
        max_chars: fixed(number),
        format: fixed(callback),
        editor: fixed(command_or_null),
        source: fixed(service_with('links')),
    },
    render({ label: labelled = false, max_chars = 20, format, editor, source }) {
        const n = /** @type {NetworkService} */ (source ?? svc.network);
        const link = () => carrier(n);
        const off = () => n.has_wifi.get() && !n.wifi_enabled.get() && link() === null;
        const name = () => {
            const l = link();
            if (l) return format ? String(format(plain(l))) : l.name.get();
            return off() ? 'Wi-Fi off' : 'offline';
        };
        const classes = {
            wifi: () => link()?.kind.get() === 'wifi',
            ethernet: () => link()?.kind.get() === 'ethernet',
            vpn: () => has_vpn(n),
            disconnected: () => link() === null,
            connecting: () => n.state.get() === 'connecting',
            limited: () => link() !== null && limited(n.connectivity.get()),
            off,
        };
        // A VPN swaps in an icon with the lock drawn in, so the widget, and a dropdown open under
        // it, keep their width as a VPN comes and goes.
        const parts = [icon_widget(() => link_icon(link(), off(), has_vpn(n)))];
        // A `format` asks for text, as `w.battery`'s does.
        if (labelled || format) parts.push(label(name, { class: 'name', max_chars }));
        return {
            child: row(parts, { class: classes }),
            props: {
                visible: n.available,
                tooltip: () => summary(n),
                dropdown: dropdown((dd) =>
                    network_details({ source, editor, on_launch: () => dd.close() }),
                ),
            },
        };
    },
});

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
 * The link's icon: the Wi-Fi signal, the cable, or offline / Wi-Fi off. With a VPN up, the signal
 * with a lock drawn in, or on a cable (no such icon) the VPN's own.
 *
 * @param {NetworkLink | null} link
 * @param {boolean} off
 * @param {boolean} [vpn]
 */
export function link_icon(link, off, vpn = false) {
    if (link?.kind.get() === 'wifi') return icon.wifi(link.strength.get(), { lock: vpn });
    if (link) return vpn ? icon.vpn : icon.ethernet;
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
    if (!link) return n.has_wifi.get() && !n.wifi_enabled.get() ? 'Wi-Fi off' : 'Offline';
    // Names are escaped: the tooltip is markup, and an SSID like "AT&T" would break it.
    const name = escape_markup(link.name.get());
    const parts =
        link.kind.get() === 'wifi'
            ? ['Wi-Fi', name, `signal ${format_percent(link.strength.get())}`]
            : [link.kind.get() === 'ethernet' ? 'Ethernet' : 'Connected', name];
    const vpn = /** @type {NetworkLink[]} */ (n.links.get()).find((l) => l.kind.get() === 'vpn');
    if (vpn) parts.push(`VPN ${escape_markup(vpn.name.get())}`);
    const connectivity = n.connectivity.get();
    if (connectivity === 'portal') parts.push('sign-in needed');
    else if (limited(connectivity)) parts.push('no internet');
    return parts.join(' · ');
}
