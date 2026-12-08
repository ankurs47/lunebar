// "VPN", a part of the network dropdown (network_details.js): a switch per VPN profile, one at a
// time unless asked otherwise.
import { unless_aborted } from '../report.js';
import { Signal, State } from '../signal.js';
import { column, row } from '../widgets/box.js';
import { each } from '../widgets/each.js';
import { label } from '../widgets/label.js';
import { spinner } from '../widgets/spinner.js';
import { toggle_switch } from '../widgets/switch.js';
import { service_of } from './builtin.js';
import { capitalised, error_label, reason, section } from './network_parts.js';

/**
 * @typedef {import('../svc.js').NetworkService} NetworkService
 * @typedef {import('../svc.js').NetworkProfile} NetworkProfile
 * @typedef {import('./network_parts.js').PartOptions} PartOptions
 */

/**
 * "VPN": a switch per VPN profile, its failure under it; hidden without any. One at a time by
 * default: a VPN that comes up turns the others off, after it's up, so a failure keeps the one
 * there was. `exclusive: false` lets several run. `bar.dropdowns.vpn_profiles`.
 *
 * @param {PartOptions & { exclusive?: boolean }} [options]
 */
export function vpn_profiles({ source, exclusive = true } = {}) {
    const n = service_of(source, 'network');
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
    const vpn_row = (/** @type {NetworkProfile} */ p) => profile_row(n, p, exclusive, going, mark);
    return section('VPN', 'vpns', () => vpns().length > 0, [each(vpns, vpn_row)]);
}

/**
 * A VPN's name over its status, a spinner while it changes, its switch, and its failure below.
 *
 * @param {NetworkService} n
 * @param {NetworkProfile} p
 * @param {boolean} exclusive
 * @param {State} going `Record<string, boolean>`: what each VPN is on its way to, by id
 * @param {Mark} mark
 */
function profile_row(n, p, exclusive, going, mark) {
    const error = new State('');
    const to = () => /** @type {Record<string, boolean>} */ (going.get())[String(id_of(p))];
    const status = () => (to() === undefined ? '' : to() ? 'Connecting…' : 'Disconnecting…');
    /** @param {boolean} on */
    const toggle = (on) => switching(n, p, on, exclusive, mark, error);
    return column([
        row(
            [
                names(p, status),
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
}

/**
 * A VPN's name over its status, shown while it changes.
 *
 * @param {NetworkProfile} p
 * @param {() => string} status
 */
function names(p, status) {
    return column(
        [
            label(() => p.name.get(), { xalign: 0, max_chars: 30 }),
            label(status, { class: 'status', xalign: 0, visible: () => status() !== '' }),
        ],
        { hexpand: true, valign: 'center' },
    );
}

/**
 * A switch's work: `switch_vpn`, its failure's reason into `error`. A generator, so each step
 * resumes under the switch's owner (the switch runs it as a task and waits for it, going back if
 * it failed).
 *
 * @param {NetworkService} n
 * @param {NetworkProfile} p
 * @param {boolean} on
 * @param {boolean} exclusive
 * @param {Mark} mark
 * @param {State} error
 * @returns {Generator<Promise<unknown>, void, unknown>}
 */
function* switching(n, p, on, exclusive, mark, error) {
    error.set('');
    try {
        yield* switch_vpn(n, p, on, exclusive, mark);
    } catch (e) {
        unless_aborted((x) => error.set(capitalised(reason(x))))(e);
    }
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
