// What the network widget and its dropdown share (builtins.md, `w.network`): the state read from
// the service, its icons and summary.
import { format, icon } from '../../lunebar/api.js';

/**
 * @typedef {import('../../lunebar/services/svc.js').NetworkService} NetworkService
 * @typedef {import('../../lunebar/services/svc.js').NetworkLink} NetworkLink
 */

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
export function unlinked(n) {
    if (n.state.get() === 'connecting') return 'Connecting…';
    return wifi_off(n) ? 'Wi-Fi off' : 'Offline';
}

/** @param {NetworkService} n */
export function has_vpn(n) {
    return /** @type {NetworkLink[]} */ (n.links.get()).some((l) => l.kind.get() === 'vpn');
}

/**
 * Connectivity short of the internet; `unknown` (NetworkManager doesn't check) isn't.
 *
 * @param {string} connectivity
 */
export function limited(connectivity) {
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
