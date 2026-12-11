// svc.notifications (services.md): the daemon named by GetServerInformation on a fake
// `org.freedesktop.Notifications` owner (host::fake_bus, on a private bus), and the swaync adapter
// over a fake swaync-client (fixtures/swaync-client) emitting waybar JSON.
import { host, request } from 'lunebar:/lunebar/host.js';
import { notifications } from 'lunebar:/lunebar/notifications.js';
import { Owner, root } from 'lunebar:/lunebar/owner.js';
import { swaync } from 'lunebar:/lunebar/swaync.js';
import { config_dir, dbus, effect, state } from 'lunebar';
import { assert_eq, run, settle, test, thrown, until, wait } from './harness.js';

/** @type {{ name: string, path: string }} */
const service = await request(root, 'dbus_service');

const dir = host.temp_dir();
const client = ['sh', `${config_dir}/fixtures/swaync-client`, dir];
const state_file = `${dir}/state`;
const calls_file = `${dir}/calls`;
const calls = () => (host.read_text(calls_file) ?? '').trim().split('\n').filter(Boolean);

/** An adapter whose state the test sets, and that records what it was asked. */
function fake_adapter(can = { panel: true, dnd: true }) {
    const asked = /** @type {string[]} */ ([]);
    const dnd = state(false);
    return {
        asked,
        count: state(2),
        dnd,
        can: Object.freeze(can),
        set_dnd: (/** @type {boolean} */ on) => asked.push(`dnd ${on}`),
        toggle_panel: () => asked.push('panel'),
    };
}

/** @param {Record<string, ReturnType<typeof fake_adapter>>} adapters */
const on_fake_bus = (adapters) =>
    notifications({
        bus: dbus.session,
        name: service.name,
        path: service.path,
        iface: service.name,
        adapters,
    });

/**
 * Reads `signals` in an effect, so the service runs, until the returned owner is disposed.
 *
 * @param {{ get(): unknown }[]} signals
 */
function reading(signals) {
    const owner = new Owner();
    owner.run(() => effect(() => signals.map((s) => s.get())));
    return owner;
}

/**
 * Waits for the live handles to come back to `before`: a command just run (`-t -sw`) may still
 * be exiting.
 *
 * @param {Record<string, number>} before
 */
async function assert_drained(before) {
    const now = () => JSON.stringify(host.handle_counts());
    await settle();
    host.gc();
    await until(() => now() === JSON.stringify(before)).catch(() => {});
    assert_eq(host.handle_counts(), before, 'live handles after the last reader');
}

test('swaync: the count and DND from its waybar stream; DND and the panel by command', async () => {
    host.write_file(state_file, '0 0\n');
    host.write_file(calls_file, '');
    const before = host.handle_counts();
    const a = swaync(client);
    const owner = reading([a.count, a.dnd]);
    await until(() => a.count.peek() === 0 && a.dnd.peek() === false);
    host.write_file(state_file, '3 0\n');
    await until(() => a.count.peek() === 3);
    a.set_dnd(true);
    await until(() => a.dnd.peek() === true);
    a.toggle_panel();
    await until(() => calls().length === 2);
    assert_eq(calls(), ['-dn', '-t -sw']);
    owner.dispose();
    await assert_drained(before);
});

test('the daemon comes from GetServerInformation, live; an unknown one is unavailable', async () => {
    const adapter = fake_adapter();
    const n = on_fake_bus({ swaync: adapter });
    await settle();
    const before = host.handle_counts();
    const owner = reading([n.available, n.daemon, n.count]);
    await wait(50);
    assert_eq([n.available.peek(), n.daemon.peek(), n.count.peek()], [false, null, 0], 'no owner');
    host.dbus_server('SwayNotificationCenter');
    host.dbus_own(true);
    await until(() => n.daemon.peek() === 'swaync');
    assert_eq([n.available.peek(), n.count.peek()], [true, 2]);
    host.dbus_own(false);
    await until(() => n.daemon.peek() === null);
    host.dbus_server('dunst');
    host.dbus_own(true);
    await wait(100);
    assert_eq([n.available.peek(), n.daemon.peek()], [false, null], 'no dunst adapter yet');
    host.dbus_own(false);
    await wait(50);
    host.dbus_server('SwayNotificationCenter');
    host.dbus_own(true);
    await until(() => n.daemon.peek() === 'swaync');
    host.dbus_own(false);
    owner.dispose();
    await assert_drained(before);
});

test('dnd and toggle_panel go to the adapter, by what it can do', async () => {
    const full = fake_adapter();
    const n = on_fake_bus({ swaync: full });
    const owner = reading([n.available, n.dnd, n.can]);
    await wait(50);
    assert_eq(thrown(() => n.toggle_panel()).message, 'notifications: unavailable');
    host.dbus_own(true);
    await until(() => n.available.peek() === true);
    n.dnd.set(true);
    n.dnd.set(false);
    n.toggle_panel();
    assert_eq(full.asked, ['dnd true', 'panel'], 'setting the value it has is ignored');
    owner.dispose();
    host.dbus_own(false);
    await settle();

    const limited = on_fake_bus({ swaync: fake_adapter({ panel: false, dnd: true }) });
    const again = reading([limited.available, limited.can]);
    host.dbus_own(true);
    await until(() => limited.available.peek() === true);
    assert_eq(limited.can.peek(), { panel: false, dnd: true });
    assert_eq(
        thrown(() => limited.toggle_panel()).message,
        'notifications: the daemon has no panel',
    );
    again.dispose();
    host.dbus_own(false);
});

await run();
