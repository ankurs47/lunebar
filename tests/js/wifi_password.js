// Joining a new secured network from the networks list where a dropdown's entry gets keys
// (`entry_keys`): a click unfolds a password entry under the row, Enter joins with the password,
// and WEP still says to use the editor. Without `entry_keys` (network_widgets.js) it always does.
// Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/host.js';
import { assert_eq, needs_display, run, settle, test } from './harness.js';

needs_display();

host.fake_compositor({ caps: ['entry_keys'] });
host.fake_network({
    primary: null,
    links: [],
    networks: [
        { ssid: 'Locked', strength: 30, security: 'wpa2' },
        { ssid: 'Old', strength: 20, security: 'wep' },
    ],
    connections: [],
});
const { dropdowns } = await import('lunebar');
const { opened, texts, with_class } = await import('./tree.js');

/** @typedef {import('lunebar:/lunebar/host_functions.js').Inspected} Tree */

/**
 * Every widget of GTK type `type` under `t`.
 *
 * @param {Tree} t
 * @param {string} type
 * @returns {Tree[]}
 */
const of_type = (t, type) => [
    ...(t.type === type ? [t] : []),
    ...t.children.flatMap((c) => of_type(c, type)),
];

test('a new WPA network unfolds a password entry; Enter joins with it; forget', async () => {
    const open = opened(() => dropdowns.wifi_networks());
    /** @param {string} ssid */
    const row = (ssid) => {
        const found = with_class(open.tree(), 'network').find((r) => texts(r).includes(ssid));
        if (!found) throw new Error(`no row for ${ssid}`);
        return found;
    };
    /** @param {string} ssid */
    const click = (ssid) => {
        const [button] = row(ssid).children;
        host.emit(/** @type {number} a widget JS made */ (button.id), 'clicked', null);
    };
    assert_eq(of_type(open.tree(), 'GtkEntry').length, 0);
    click('Locked');
    await settle();
    const [entry] = of_type(open.tree(), 'GtkEntry');
    const id = /** @type {number} a widget JS made */ (entry?.id);
    assert_eq([host.get(id, 'visibility'), host.get(id, 'placeholder_text')], [false, 'Password']);
    host.network_requests();
    host.emit(id, 'submit', null);
    await settle();
    assert_eq(host.network_requests(), [], 'nothing typed');
    host.emit(id, 'input', 'hunter2');
    host.emit(id, 'submit', null);
    await settle();
    assert_eq(host.network_requests(), ['Join { ssid: "Locked", password: Some("hunter2") }']);
    assert_eq(of_type(open.tree(), 'GtkEntry').length, 0, 'folded once joined');
    // Joined, so saved: a forget button beside it, and only it.
    const forgets = with_class(open.tree(), 'forget');
    assert_eq(forgets.length, 1);
    host.emit(/** @type {number} a widget JS made */ (forgets[0].id), 'clicked', null);
    await settle();
    assert_eq(host.network_requests(), ['Forget("Locked")']);
    assert_eq(with_class(open.tree(), 'forget').length, 0, 'not saved any more');
    click('Old');
    await settle();
    assert_eq(texts(row('Old')).includes('Needs a password: use the editor'), true);
    open.dispose();
});

await run();
