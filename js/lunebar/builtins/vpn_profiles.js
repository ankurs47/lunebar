// "VPN", a part of the network dropdown (network_details.js): a switch per VPN profile, one at a
// time unless asked otherwise.
import { action, check, state, w } from '../index.js';
import { service_of } from './source.js';

/**
 * @typedef {import('../svc.js').NetworkService} NetworkService
 * @typedef {import('../svc.js').NetworkProfile} NetworkProfile
 * @typedef {import('../signal.js').State<Record<string, boolean>>} Going what each VPN is on its
 *   way to, by id, while a switch's work runs
 */

/**
 * "VPN": a switch per VPN profile, its failure under it; hidden without any. One at a time by
 * default: a VPN that comes up turns the others off, after it's up, so a failure keeps the one
 * there was. `exclusive: false` lets several run. `bar.dropdowns.vpn_profiles`.
 *
 * @param {{ source?: NetworkService, exclusive?: boolean }} [options]
 */
export function vpn_profiles({ source, exclusive = true } = {}) {
    const n = /** @type {NetworkService} */ (service_of(source, 'network'));
    const vpns = () =>
        /** @type {NetworkProfile[]} */ (n.connections.get()).filter((p) => p.kind.get() === 'vpn');
    // A switch shows where its VPN is going at once, with "Connecting…" or "Disconnecting…" under
    // the name, instead of GTK's half-on look; the others an exclusive switch turns off too.
    /** @type {Going} */
    const going = state({});
    /** @type {Mark} */
    const mark = (id, on) => {
        const next = { ...going.peek() };
        if (on === null) delete next[String(id)];
        else next[String(id)] = on;
        going.set(next);
    };
    const vpn_row = (/** @type {NetworkProfile} */ p) => profile_row(n, p, exclusive, going, mark);
    return w.section('VPN', [w.each(vpns, vpn_row)], {
        class: 'vpns',
        tone: 'info',
        visible: () => vpns().length > 0,
    });
}

/**
 * A VPN's name over its status, a spinner while it changes, its switch, and its failure's reason
 * below.
 *
 * @param {NetworkService} n
 * @param {NetworkProfile} p
 * @param {boolean} exclusive
 * @param {Going} going
 * @param {Mark} mark
 */
function profile_row(n, p, exclusive, going, mark) {
    const to = () => going.get()[String(id_of(p))];
    const status = () => (to() === undefined ? '' : to() ? 'Connecting…' : 'Disconnecting…');
    const toggle = action(function* (/** @type {boolean} */ on) {
        yield* switch_vpn(n, p, on, exclusive, mark);
    });
    const changing = () => status() !== '';
    return w.column([
        w.row(
            [
                w.column(
                    [
                        w.label(() => p.name.get(), { xalign: 0, max_chars: 30 }),
                        w.label(status, {
                            xalign: 0,
                            visible: changing,
                            tone: 'info',
                        }),
                    ],
                    { hexpand: true, valign: 'center' },
                ),
                w.spinner(changing, { visible: changing }),
                w.switch(() => to() ?? p.active.get(), {
                    valign: 'center',
                    // Not again until this one's change settles.
                    sensitive: () => !changing(),
                    on_toggle: toggle,
                }),
            ],
            { spacing: 10 },
        ),
        w.label(() => toggle.error.get()?.reason ?? null, {
            class: 'error',
            tone: 'danger',
            xalign: 0,
            wrap: true,
        }),
    ]);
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
    const { id } = x;
    // Checked: a signal has `peek`.
    return check.signal(id) === null ? /** @type {{ peek: () => unknown }} */ (id).peek() : id;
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
