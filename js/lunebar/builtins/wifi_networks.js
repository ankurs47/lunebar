// "Networks", a part of the network dropdown (network_details.js): the Wi-Fi networks in range
// (the networks feed scans while it shows), connected first, then saved (marked), then the rest. A
// click joins a saved or open network, "Connecting…" while it does and the reason under the row
// when it fails. A click on a new WPA network unfolds a password entry under it where a dropdown's
// entry gets keys (`bar.caps.entry_keys`); elsewhere, and for WEP and enterprise networks, it says
// to use the editor.
import { action, caps, format, icon, state, w } from '../index.js';
import { service_of } from './source.js';

/** The kinds of security a password alone joins. */
const PASSWORD_ONLY = ['wpa2', 'wpa3'];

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
            w.label('Scanning…', {
                emphasis: 'muted',
                xalign: 0,
                visible: () => networks().length === 0,
            }),
            w.each(networks, network_row),
        ],
        { class: 'wifi_networks', tone: 'info', visible: radio },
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
 * when it would need a password, a tick when connected, else its strength; a click joins it, or
 * unfolds a password entry under it, and a failure's reason shows under it. A saved one has a
 * button beside it that forgets it.
 *
 * @param {WifiNetwork} net
 */
function network_row(net) {
    const asking = state(false);
    const password = state('');
    // `null`: the row was clicked; a string: the password typed, folded away while it connects
    // and unfolded, emptied, if that fails.
    const join = action(function* (/** @type {string | null} */ typed) {
        if (net.active.peek()) return;
        if (typed === null && !net.known.peek() && net.security.peek() !== 'open') {
            if (!takes_password(net)) throw needs_editor();
            asking.set(!asking.peek());
            return;
        }
        if (typed === null) {
            yield net.join();
            return;
        }
        asking.set(false);
        try {
            yield net.join({ password: typed });
            password.set('');
        } catch (e) {
            password.set('');
            asking.set(true);
            throw e;
        }
    });
    const forget = action(() => net.forget());
    return w.column([
        w.row([
            item_of(net, join, forget),
            w.show(
                net.known,
                w.button(w.icon(icon.close), {
                    class: 'forget',
                    emphasis: 'muted',
                    tooltip: () => `Forget ${net.ssid.get()}`,
                    sensitive: () => !forget.running.get() && !join.running.get(),
                    on_click: () => forget(),
                }),
            ),
        ]),
        w.show(
            asking,
            w.entry(password, {
                class: 'password',
                password: true,
                placeholder: 'Password',
                on_submit: (t) => (t ? join(t) : undefined),
            }),
        ),
    ]);
}

/**
 * Whether `net` is joined by typing its password here.
 *
 * @param {WifiNetwork} net
 */
function takes_password(net) {
    return caps.entry_keys && PASSWORD_ONLY.includes(net.security.peek());
}

function needs_editor() {
    return Object.assign(new Error('a new secured network needs a password'), {
        reason: 'Needs a password: use the editor',
    });
}

/**
 * The row's item.
 *
 * @param {WifiNetwork} net
 * @param {import('../action.js').Action<[string | null], void>} join
 * @param {import('../action.js').Action<[], void>} forget
 */
function item_of(net, join, forget) {
    const busy = () => join.running.get();
    const status = () => (busy() ? 'Connecting…' : net.active.get() ? 'Connected' : null);
    return w.item({
        icon: () => icon.wifi(net.strength.get()),
        title: () => net.ssid.get(),
        subtitle: status,
        trailing: marks(net, busy),
        busy,
        error: () => join.error.get() ?? forget.error.get(),
        class: { network: true, active: net.active, known: net.known },
        // The connected one is the one selected state; unknown networks read quiet.
        selected: net.active,
        emphasis: () => (net.known.get() ? null : 'dim'),
        hexpand: true,
        tooltip: () => (net.active.get() ? null : `Connect to ${net.ssid.get()}`),
        on_click: () => join(null),
    });
}

/**
 * A network row's trailing marks: saved, needs a password, connected, else its strength; quiet
 * marks, a tabular strength.
 *
 * @param {WifiNetwork} net
 * @param {() => boolean} busy
 */
function marks(net, busy) {
    return w.row(
        [
            w.icon(icon.saved, {
                class: 'saved',
                tooltip: 'Saved',
                visible: () => net.known.get(),
            }),
            w.icon(icon.lock, {
                class: 'lock',
                tooltip: 'Needs a password',
                visible: () => !net.known.get() && net.security.get() !== 'open',
            }),
            w.icon(icon.check, { class: 'tick', visible: () => net.active.get() && !busy() }),
            w.label(() => format.percent(net.strength.get()), {
                class: 'strength',
                min_chars: 4,
                visible: () => !net.active.get() && !busy(),
            }),
        ],
        { emphasis: 'muted' },
    );
}
