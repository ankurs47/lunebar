// "Networks", a part of the network dropdown (network_details.js): the Wi-Fi networks in range
// (the networks feed scans while it shows), connected first, then saved (marked), then the rest. A
// click joins a saved or open network, "Connecting…" while it does and the reason under the row
// when it fails. A click on a new WPA network unfolds a password entry under it, one at a time,
// where a dropdown's entry gets keys (`bar.caps.entry_keys`); elsewhere, and for WEP and
// enterprise networks, it says to use the editor.
import { action, caps, format, icon, state, w } from '../../lunebar/api.js';
import { service_of } from '../source.js';
import { wifi_on } from './shared.js';

/** The kinds of security a password alone joins. */
const PASSWORD_ONLY = ['wpa2', 'wpa3'];

/**
 * @typedef {import('../../lunebar/services/svc.js').WifiNetwork} WifiNetwork
 * @typedef {import('../../lunebar/services/svc.js').NetworkService} NetworkService
 * @typedef {{ source?: NetworkService }} PartOptions `source`: a service in place of `svc.network`
 * @typedef {import('../../lunebar/reactive/signal.js').State<string | null>} Asking the SSID whose password entry is
 *   open, or null
 * @typedef {import('../../lunebar/reactive/signal.js').State<string>} Password what the open entry holds
 */

/**
 * "Networks": those in range while the radio is on, the connected one first, then the saved
 * ones, then the rest, each group by strength. `bar.dropdowns.wifi_networks`.
 *
 * @param {PartOptions} [options]
 */
export function wifi_networks({ source } = {}) {
    const n = /** @type {NetworkService} */ (service_of(source, 'network'));
    const radio = () => wifi_on(n);
    // Read only while the radio is on, so the networks feed (and its scans) runs only then.
    const networks = () =>
        radio() ? ordered(/** @type {WifiNetwork[]} */ (n.networks.get())) : [];
    /** @type {Asking} */
    const asking = state(/** @type {string | null} */ (null));
    /** @type {Password} */
    const password = state('');
    return w.section(
        'Networks',
        [
            // Built while the radio is on, so turning it on scans again.
            w.show(radio, () => scan_state(n, () => networks().length === 0)),
            w.each(networks, (/** @type {WifiNetwork} */ net) =>
                network_row(net, asking, password),
            ),
        ],
        { class: 'wifi_networks', tone: 'info', visible: radio },
    );
}

/**
 * The line while no network is listed: "Scanning…" while the scan this starts runs, then "No
 * networks in range".
 *
 * @param {NetworkService} n
 * @param {() => boolean} none
 */
function scan_state(n, none) {
    const scan = action(() => n.scan());
    scan();
    return w.label(() => (scan.running.get() ? 'Scanning…' : 'No networks in range'), {
        class: 'scan_state',
        emphasis: 'muted',
        xalign: 0,
        visible: none,
    });
}

/**
 * Connected first, then saved, then the rest; by strength within each.
 *
 * @param {WifiNetwork[]} networks
 */
export function ordered(networks) {
    const rank = (/** @type {WifiNetwork} */ n) => (n.active.get() ? 0 : n.known.get() ? 1 : 2);
    const strength = (/** @type {WifiNetwork} */ n) => n.strength.get() || 0;
    return [...networks].sort((a, b) => rank(a) - rank(b) || strength(b) - strength(a));
}

/**
 * A network: its item, a forget button beside it when saved, and its password entry under it
 * while it's the one asking.
 *
 * @param {WifiNetwork} net
 * @param {Asking} asking
 * @param {Password} password
 */
function network_row(net, asking, password) {
    const join = joining(net, asking, password);
    const forget = action(() => net.forget());
    const open = () => asking.get() === net.id;
    return w.column([
        w.row([
            item_of(net, join, forget, open),
            w.show(
                net.known,
                w.icon_button(icon.close, {
                    class: 'forget',
                    tone: 'danger',
                    emphasis: 'muted',
                    tooltip: () => `Forget ${net.ssid.get()}`,
                    confirm: 'Click again to forget',
                    sensitive: () => !forget.running.get() && !join.running.get(),
                    on_click: () => forget(),
                }),
            ),
        ]),
        w.show(open, () => password_form(password, (t) => (t ? join(t) : undefined))),
    ]);
}

/**
 * Joining `net`. `null`: the row was clicked, which joins it, or for a new secured network opens
 * its password entry (closing any other) or closes it again; a string: the password typed. The
 * entry folds while it connects and opens again, emptied, if that fails.
 *
 * @param {WifiNetwork} net
 * @param {Asking} asking
 * @param {Password} password
 */
function joining(net, asking, password) {
    return action(function* (/** @type {string | null} */ typed) {
        if (net.active.peek()) return;
        password.set('');
        if (typed === null && !net.known.peek() && net.security.peek() !== 'open') {
            const again = asking.peek() === net.id;
            asking.set(again || !takes_password(net) ? null : net.id);
            if (!takes_password(net)) throw needs_editor(net);
            return;
        }
        // Another network's entry closes: one thing at a time.
        if (asking.peek() !== net.id) asking.set(null);
        if (typed === null) {
            yield net.join();
            return;
        }
        asking.set(null);
        try {
            yield net.join({ password: typed });
        } catch (e) {
            asking.set(net.id);
            throw e;
        } finally {
            password.set('');
        }
    });
}

/**
 * The password entry with a Connect button, and the hint that Enter connects too.
 *
 * @param {Password} password
 * @param {(typed: string) => unknown} submit
 */
function password_form(password, submit) {
    return w.column(
        [
            w.row(
                [
                    w.entry(password, {
                        class: 'password',
                        password: true,
                        placeholder: 'Password',
                        hexpand: true,
                        on_submit: submit,
                    }),
                    w.button('Connect', {
                        class: 'connect',
                        sensitive: () => password.get() !== '',
                        on_click: () => submit(password.peek()),
                    }),
                ],
                { gap: 'sm' },
            ),
            w.note('Enter to connect', { xalign: 0 }),
        ],
        { class: 'password_form', gap: 'xs' },
    );
}

/**
 * Whether `net` is joined by typing its password here.
 *
 * @param {WifiNetwork} net
 */
function takes_password(net) {
    return caps.entry_keys && PASSWORD_ONLY.includes(net.security.peek());
}

/**
 * Why a click can't join `net` here: an enterprise network needs sign-in details, the others a
 * password typed in the editor.
 *
 * @param {WifiNetwork} net
 */
function needs_editor(net) {
    const enterprise = net.security.peek() === 'enterprise';
    const reason = enterprise
        ? 'Needs a sign-in (802.1X): set it up in the editor'
        : 'Needs a password: use the editor';
    return Object.assign(new Error(`a new ${net.security.peek()} network needs the editor`), {
        reason,
    });
}

/**
 * The row's item; no "Connect to" tooltip while connected or while its password entry is open.
 *
 * @param {WifiNetwork} net
 * @param {import('../../lunebar/helpers/action.js').Action<[string | null], void>} join
 * @param {import('../../lunebar/helpers/action.js').Action<[], void>} forget
 * @param {() => boolean} open its password entry is open
 */
function item_of(net, join, forget, open) {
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
        tooltip: () => (net.active.get() || open() ? null : `Connect to ${net.ssid.get()}`),
        on_click: () => join(null),
    });
}

/**
 * A network row's trailing marks: saved, needs a password, connected, else its strength; quiet
 * marks, a tabular strength aligned to the right.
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
                xalign: 1,
                visible: () => !net.active.get() && !busy(),
            }),
        ],
        { emphasis: 'muted' },
    );
}
