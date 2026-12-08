// "Networks", a part of the network dropdown (network_details.js): the Wi-Fi networks in range
// (the networks feed scans while it shows), connected first, then saved (marked), then the rest. A
// click joins a saved or open network, "Connecting…" while it does and the reason under the row
// when it fails; a new secured network says to use the editor until text entries land (#70).
import { percent as format_percent } from '../format.js';
import { icon } from '../icons/icon.js';
import { unless_aborted } from '../report.js';
import { State } from '../signal.js';
import { column, row } from '../widgets/box.js';
import { button } from '../widgets/button.js';
import { each } from '../widgets/each.js';
import { icon as icon_widget } from '../widgets/icon.js';
import { label } from '../widgets/label.js';
import { spinner } from '../widgets/spinner.js';
import { service_of } from './builtin.js';
import { capitalised, error_label, reason, section } from './parts.js';
import { escape_markup } from './windows.js';

/**
 * @typedef {import('../svc.js').WifiNetwork} WifiNetwork
 * @typedef {import('./parts.js').PartOptions} PartOptions
 *
 * @typedef {object} Joining which network is being joined, and why the last join failed, by SSID
 * @property {State} busy the SSID being joined, or null
 * @property {State} errors `Record<string, string>`
 */

/**
 * "Networks": those in range while the radio is on, the connected one first, then the saved
 * ones, then the rest, each group by strength. `bar.dropdowns.wifi_networks`.
 *
 * @param {PartOptions} [options]
 */
export function wifi_networks({ source } = {}) {
    const n = service_of(source, 'network');
    const joining = { busy: new State(null), errors: new State({}) };
    const radio = () => n.has_wifi.get() && n.wifi_enabled.get();
    // Read only while the radio is on, so the networks feed (and its scans) runs only then.
    const networks = () =>
        radio() ? ordered(/** @type {WifiNetwork[]} */ (n.networks.get())) : [];
    const row_of = (/** @type {WifiNetwork} */ w) => network_row(w, joining);
    return section('Networks', 'network_section wifi_networks', radio, [
        label('Scanning…', { class: 'empty', visible: () => networks().length === 0 }),
        each(networks, row_of),
    ]);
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
 * when it would need a password, a tick when connected, else its strength; a click joins it.
 *
 * @param {WifiNetwork} w
 * @param {Joining} joining
 */
function network_row(w, joining) {
    const busy = () => joining.busy.get() === w.id;
    const error = () => /** @type {Record<string, string>} */ (joining.errors.get())[w.id] ?? '';
    const status = () => (busy() ? 'Connecting…' : w.active.get() ? 'Connected' : '');
    const names = column(
        [
            label(() => w.ssid.get(), { class: 'ssid', xalign: 0, max_chars: 28 }),
            label(status, { class: 'status', xalign: 0, visible: () => status() !== '' }),
        ],
        { hexpand: true, valign: 'center' },
    );
    return column([
        button(
            row([
                icon_widget(() => icon.wifi(w.strength.get()), { class: 'signal' }),
                names,
                ...marks(w, busy),
            ]),
            {
                class: { network: true, active: w.active, known: w.known },
                tooltip: () =>
                    w.active.get() ? null : `Connect to ${escape_markup(w.ssid.get())}`,
                on_click: () => join(w, joining),
            },
        ),
        error_label(error),
    ]);
}

/**
 * A network row's trailing marks: saved, needs a password, joining, connected, else its strength.
 *
 * @param {WifiNetwork} w
 * @param {() => boolean} busy
 */
function marks(w, busy) {
    return [
        icon_widget(icon.saved, { class: 'saved', tooltip: 'Saved', visible: () => w.known.get() }),
        icon_widget(icon.lock, {
            class: 'lock',
            tooltip: 'Needs a password',
            visible: () => !w.known.get() && w.security.get() !== 'open',
        }),
        spinner(busy, { visible: busy }),
        icon_widget(icon.check, { class: 'tick', visible: () => w.active.get() && !busy() }),
        label(() => format_percent(w.strength.get()), {
            class: 'strength',
            visible: () => !w.active.get() && !busy(),
        }),
    ];
}

/**
 * Joins `w`, unless it's active or another join is running. A new secured network needs a typed
 * password, which waits for text entries (#70).
 *
 * @param {WifiNetwork} w
 * @param {Joining} joining
 */
function join(w, joining) {
    if (w.active.peek() || joining.busy.peek() !== null) return;
    /** @param {string} text */
    const set_error = (text) => joining.errors.set({ ...joining.errors.peek(), [w.id]: text });
    if (!w.known.peek() && w.security.peek() !== 'open') {
        set_error('Needs a password: use the editor');
        return;
    }
    set_error('');
    joining.busy.set(w.id);
    w.join()
        .catch(unless_aborted((e) => set_error(capitalised(reason(e)))))
        .finally(() => joining.busy.set(null));
}
