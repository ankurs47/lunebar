// "Networks", a part of the network dropdown (network_details.js): the Wi-Fi networks in range
// (the networks feed scans while it shows), connected first, then saved (marked), then the rest. A
// click joins a saved or open network, "Connecting…" while it does and the reason under the row
// when it fails; a new secured network says to use the editor until text entries land (#70).
import { action, format, icon, w } from '../index.js';
import { service_of } from './source.js';

/**
 * @typedef {import('../svc.js').WifiNetwork} WifiNetwork
 * @typedef {import('../svc.js').NetworkService} NetworkService
 * @typedef {{ source?: NetworkService }} PartOptions `source`: a service in place of `svc.network`
 */

/**
 * "Networks": those in range while the radio is on, the connected one first, then the saved
 * ones, then the rest, each group by strength. `bar.dropdowns.wifi_networks`.
 *
 * @param {PartOptions} [options]
 */
export function wifi_networks({ source } = {}) {
    const n = /** @type {NetworkService} */ (service_of(source, 'network'));
    const radio = () => n.has_wifi.get() && n.wifi_enabled.get();
    // Read only while the radio is on, so the networks feed (and its scans) runs only then.
    const networks = () =>
        radio() ? ordered(/** @type {WifiNetwork[]} */ (n.networks.get())) : [];
    return w.section(
        'Networks',
        [
            w.label('Scanning…', { class: 'empty', visible: () => networks().length === 0 }),
            w.each(networks, network_row),
        ],
        { class: 'network_section wifi_networks', visible: radio },
    );
}

/**
 * Connected first, then saved, then the rest; by strength within each.
 *
 * @param {WifiNetwork[]} networks
 */
export function ordered(networks) {
    const rank = (/** @type {WifiNetwork} */ w) => (w.active.get() ? 0 : w.known.get() ? 1 : 2);
    const strength = (/** @type {WifiNetwork} */ w) => w.strength.get() || 0;
    return [...networks].sort((a, b) => rank(a) - rank(b) || strength(b) - strength(a));
}

/**
 * A network: its signal, its SSID over "Connected" or "Connecting…", a bookmark when saved, a lock
 * when it would need a password, a tick when connected, else its strength; a click joins it, and
 * a failure's reason shows under it.
 *
 * @param {WifiNetwork} net
 */
function network_row(net) {
    const join = action(function* () {
        if (net.active.peek()) return;
        if (!net.known.peek() && net.security.peek() !== 'open') {
            throw Object.assign(new Error('a new secured network needs a password'), {
                reason: 'Needs a password: use the editor',
            });
        }
        yield net.join();
    });
    const busy = () => join.running.get();
    const status = () => (busy() ? 'Connecting…' : net.active.get() ? 'Connected' : null);
    return w.item({
        icon: () => icon.wifi(net.strength.get()),
        title: () => net.ssid.get(),
        subtitle: status,
        trailing: marks(net, busy),
        busy,
        error: join.error,
        class: { network: true, active: net.active, known: net.known },
        tooltip: () => (net.active.get() ? null : `Connect to ${net.ssid.get()}`),
        on_click: join,
    });
}

/**
 * A network row's trailing marks: saved, needs a password, connected, else its strength.
 *
 * @param {WifiNetwork} net
 * @param {() => boolean} busy
 */
function marks(net, busy) {
    return w.row([
        w.icon(icon.saved, { class: 'saved', tooltip: 'Saved', visible: () => net.known.get() }),
        w.icon(icon.lock, {
            class: 'lock',
            tooltip: 'Needs a password',
            visible: () => !net.known.get() && net.security.get() !== 'open',
        }),
        w.icon(icon.check, { class: 'tick', visible: () => net.active.get() && !busy() }),
        w.label(() => format.percent(net.strength.get()), {
            class: 'strength',
            visible: () => !net.active.get() && !busy(),
        }),
    ]);
}
