// The network dropdown (builtins.md, `w.network`; `bar.dropdowns.network`) and its parts, each also
// exported for a config's own panel: a header with the connection and the Wi-Fi switch;
// `network_connection`, the addresses and the live rates (the rates feed runs while it shows);
// `vpn_profiles`, a switch per VPN profile; `wifi_networks` (the networks feed scans while it
// shows): the networks in range, connected first, then saved (marked), then the rest. A click joins a saved
// or open network, "Connecting…" while it does and the reason under the row when it fails; a new
// secured network says to use the editor until text entries land (#70). Then the editor button.
// Built per open.
import { icon } from '../icons/icon.js';
import { Signal, State } from '../signal.js';
import { spawn } from '../streams.js';
import { svc } from '../svc.js';
import { column, row } from '../widgets/box.js';
import { button } from '../widgets/button.js';
import { each } from '../widgets/each.js';
import { icon as icon_widget } from '../widgets/icon.js';
import { label } from '../widgets/label.js';
import { spinner } from '../widgets/spinner.js';
import { toggle_switch } from '../widgets/switch.js';
import { format_percent } from './mixer.js';
import { carrier, link_icon } from './network.js';
import { escape_markup } from './windows.js';

/**
 * @typedef {import('../svc.js').NetworkService} NetworkService
 * @typedef {import('../svc.js').NetworkLink} NetworkLink
 * @typedef {import('../svc.js').WifiNetwork} WifiNetwork
 * @typedef {import('../svc.js').NetworkProfile} NetworkProfile
 *
 * @typedef {object} DetailsOptions
 * @property {NetworkService} [source] a service in place of `svc.network`
 * @property {string[] | null} [editor] the editor button's command; `null` drops the button
 * @property {() => void} [on_launch] called before the editor starts: the dropdown closing
 *
 * @typedef {{ source?: NetworkService }} PartOptions `source`: a service in place of
 *   `svc.network`
 *
 * @typedef {object} Joining which network is being joined, and why the last join failed, by SSID
 * @property {State} busy the SSID being joined, or null
 * @property {State} errors `Record<string, string>`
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
 * "Connection": the link's addresses, gateway, DNS and MAC, and the rates now; hidden while
 * offline. `bar.dropdowns.network_connection`.
 *
 * @param {PartOptions} [options]
 */
export function network_connection({ source } = {}) {
    const n = source ?? svc.network;
    const link = () => carrier(n);
    /**
     * A field's text from the link: a list joined, a missing value empty.
     *
     * @param {(l: NetworkLink) => unknown} read
     * @returns {() => string}
     */
    const text = (read) => () => {
        const l = link();
        const v = l ? read(l) : null;
        if (Array.isArray(v)) return v.join(', ');
        return typeof v === 'string' ? v : '';
    };
    /**
     * @param {string} name
     * @param {() => string} value
     */
    const field = (name, value) =>
        row([caption(name), label(value, { class: 'value', xalign: 0, wrap: true })], {
            class: 'field',
            visible: () => value() !== '',
        });
    const rates = row(
        [
            // Read only while connected, so a dropdown opened offline doesn't run the rates feed.
            label(() => (link() ? `↓ ${format_rate(n.rx_rate.get())}` : ''), {
                class: 'rx',
                xalign: 0,
            }),
            label(() => (link() ? `↑ ${format_rate(n.tx_rate.get())}` : ''), {
                class: 'tx',
                xalign: 0,
            }),
        ],
        { class: 'rates' },
    );
    return section('Connection', 'connection', () => link() !== null, [
        field(
            'IP',
            text((l) => l.addresses.get()),
        ),
        field(
            'Gateway',
            text((l) => l.gateway.get()),
        ),
        field(
            'DNS',
            text((l) => l.dns.get()),
        ),
        field(
            'MAC',
            text((l) => l.hw_address.get()),
        ),
        rates,
    ]);
}

/**
 * "VPN": a switch per VPN profile, its failure under it; hidden without any. One at a time by
 * default: a VPN that comes up turns the others off, after it's up, so a failure keeps the one
 * there was. `exclusive: false` lets several run. `bar.dropdowns.vpn_profiles`.
 *
 * @param {PartOptions & { exclusive?: boolean }} [options]
 */
export function vpn_profiles({ source, exclusive = true } = {}) {
    const n = source ?? svc.network;
    const vpns = () =>
        /** @type {NetworkProfile[]} */ (n.connections.get()).filter((p) => p.kind.get() === 'vpn');
    // What each VPN is on its way to, by id, while a switch's work runs: its switch shows that at
    // once, with "Connecting…" or "Disconnecting…" under the name, instead of GTK's half-on look.
    const going = new State(/** @type {Record<string, boolean>} */ ({}));
    /** @type {Mark} */
    const mark = (id, on) => {
        const next = { ...going.peek() };
        if (on === null) delete next[String(id)];
        else next[String(id)] = on;
        going.set(next);
    };
    const vpn_row = (/** @type {NetworkProfile} */ p) => {
        const error = new State('');
        const to = () => /** @type {Record<string, boolean>} */ (going.get())[String(id_of(p))];
        const status = () => (to() === undefined ? '' : to() ? 'Connecting…' : 'Disconnecting…');
        // A generator, so each step resumes under the switch's owner (the switch runs it as a task
        // and waits for it, going back if it failed); the reason shows below.
        const toggle = function* (/** @type {boolean} */ on) {
            error.set('');
            try {
                yield* switch_vpn(n, p, on, exclusive, mark);
            } catch (e) {
                unless_aborted((x) => error.set(capitalised(reason(x))))(e);
            }
        };
        const names = column(
            [
                label(() => p.name.get(), { xalign: 0, max_chars: 30 }),
                label(status, { class: 'status', xalign: 0, visible: () => status() !== '' }),
            ],
            { hexpand: true, valign: 'center' },
        );
        return column([
            row(
                [
                    names,
                    spinner(() => status() !== '', { visible: () => status() !== '' }),
                    toggle_switch(() => to() ?? p.active.get(), {
                        valign: 'center',
                        // Not again until this one's change settles.
                        sensitive: () => status() === '',
                        on_toggle: toggle,
                    }),
                ],
                { class: 'vpn' },
            ),
            error_label(() => error.get()),
        ]);
    };
    return section('VPN', 'vpns', () => vpns().length > 0, [each(vpns, vpn_row)]);
}

/**
 * Marks the VPN with `id` as on its way on or off, or (`null`) settled.
 *
 * @typedef {(id: unknown, on: boolean | null) => void} Mark
 */

/**
 * An item's id; a custom source's plain item reaches a row with its id as a signal.
 *
 * @param {{ id: unknown }} x
 */
function id_of(x) {
    return x.id instanceof Signal ? x.id.peek() : x.id;
}

/**
 * Turns the VPN `p` on or off. With `exclusive`, a VPN that comes up turns the other active VPNs
 * off once it's up, so a failure leaves the one there was. A generator: it waits more than once,
 * so it runs as a task that keeps its owner (an `async` function would lose it).
 *
 * `mark` hears what each VPN is on its way to, and when it's settled (always, failure too).
 *
 * @param {NetworkService} n
 * @param {NetworkProfile} p
 * @param {boolean} on
 * @param {boolean} exclusive
 * @param {Mark} [mark]
 * @returns {Generator<Promise<unknown>, void, unknown>}
 */
export function* switch_vpn(n, p, on, exclusive, mark = () => {}) {
    try {
        mark(id_of(p), on);
        yield on ? p.activate() : p.deactivate();
    } finally {
        mark(id_of(p), null);
    }
    if (!on || !exclusive) return;
    const others = /** @type {NetworkProfile[]} */ (n.connections.peek()).filter(
        (o) => o.kind.peek() === 'vpn' && id_of(o) !== id_of(p) && o.active.peek(),
    );
    try {
        for (const o of others) mark(id_of(o), false);
        yield Promise.all(others.map((o) => o.deactivate()));
    } finally {
        for (const o of others) mark(id_of(o), null);
    }
}

/**
 * "Networks": those in range while the radio is on, the connected one first, then the saved
 * ones, then the rest, each group by strength. `bar.dropdowns.wifi_networks`.
 *
 * @param {PartOptions} [options]
 */
export function wifi_networks({ source } = {}) {
    const n = source ?? svc.network;
    const joining = { busy: new State(null), errors: new State({}) };
    const radio = () => n.has_wifi.get() && n.wifi_enabled.get();
    // Read only while the radio is on, so the networks feed (and its scans) runs only then.
    const networks = () =>
        radio() ? ordered(/** @type {WifiNetwork[]} */ (n.networks.get())) : [];
    const row_of = (/** @type {WifiNetwork} */ w) => network_row(w, joining);
    return section('Networks', 'wifi_networks', radio, [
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
                icon_widget(icon.saved, {
                    class: 'saved',
                    tooltip: 'Saved',
                    visible: () => w.known.get(),
                }),
                icon_widget(icon.lock, {
                    class: 'lock',
                    tooltip: 'Needs a password',
                    visible: () => !w.known.get() && w.security.get() !== 'open',
                }),
                spinner(busy, { visible: busy }),
                icon_widget(icon.check, {
                    class: 'tick',
                    visible: () => w.active.get() && !busy(),
                }),
                label(() => format_percent(w.strength.get()), {
                    class: 'strength',
                    visible: () => !w.active.get() && !busy(),
                }),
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

/**
 * A rejection handler that ignores AbortErrors: the dropdown closed mid-call, and nobody's left
 * to read an error.
 *
 * @param {(e: unknown) => void} handle
 * @returns {(e: unknown) => void}
 */
function unless_aborted(handle) {
    return (e) => {
        if (!(e instanceof Error && e.name === 'AbortError')) handle(e);
    };
}

/**
 * One part: its caption over its rows.
 *
 * @param {string} name
 * @param {string} kind its class
 * @param {() => boolean} visible
 * @param {unknown[]} rows
 */
function section(name, kind, visible, rows) {
    return column([caption(name), ...rows], { class: `network_section ${kind}`, visible });
}

/** @param {string} text */
function caption(text) {
    return label(text, { class: 'caption', xalign: 0 });
}

/** @param {() => string} text */
function error_label(text) {
    return label(text, { class: 'error', xalign: 0, wrap: true, visible: () => text() !== '' });
}

/**
 * A rejected call's reason: "network: join: needs a password" → "needs a password".
 *
 * @param {unknown} e
 */
export function reason(e) {
    const message = e instanceof Error ? e.message : String(e);
    return message.replace(/^network: \w+: /, '');
}

/** @param {string} text */
function capitalised(text) {
    return text.charAt(0).toUpperCase() + text.slice(1);
}

/**
 * Bytes per second as "1.2 MB/s", "340 KB/s", "12 B/s"; "—" while unknown.
 *
 * @param {number} bytes
 */
export function format_rate(bytes) {
    if (!Number.isFinite(bytes)) return '—';
    const units = ['B/s', 'KB/s', 'MB/s', 'GB/s'];
    let value = bytes;
    let unit = 0;
    while (value >= 1000 && unit < units.length - 1) {
        value /= 1000;
        unit += 1;
    }
    const digits = unit === 0 || value >= 100 ? 0 : 1;
    return `${value.toFixed(digits)} ${units[unit]}`;
}
