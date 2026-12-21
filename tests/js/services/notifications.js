// svc.notifications (services.md): the daemon named by GetServerInformation on a fake
// `org.freedesktop.Notifications` owner (host::fake_bus, on a private bus), and the swaync adapter
// over a fake swaync-client (fixtures/swaync-client) emitting waybar JSON.
import { app_icon } from 'lunebar:/builtins/notifications/centre.js';
import { host, request } from 'lunebar:/lunebar/core/host.js';
import { Owner, root } from 'lunebar:/lunebar/reactive/owner.js';
import { is_writable } from 'lunebar:/lunebar/reactive/signal.js';
import { describe_services } from 'lunebar:/lunebar/services/custom.js';
import { notifications } from 'lunebar:/lunebar/services/notifications/index.js';
import { swaync } from 'lunebar:/lunebar/services/notifications/swaync.js';
import { config_dir, dbus, effect, icon, state } from 'lunebar';
import { assert_eq, run, settle, test, thrown, until, wait } from '../harness.js';

/** @type {{ name: string, path: string }} */
const service = await request(root, 'dbus_service');

const dir = host.temp_dir();
const client = ['sh', `${config_dir}/../fixtures/swaync-client`, dir];
const state_file = `${dir}/state`;
const calls_file = `${dir}/calls`;
const calls = () => (host.read_text(calls_file) ?? '').trim().split('\n').filter(Boolean);

const SWAYNC = { panel: true, dnd: true, history: false, dismiss: false, actions: false };
const MAKO = { panel: true, dnd: true, history: true, dismiss: true, actions: true };

/**
 * An adapter whose state the test sets, and that records what it was asked; one with `history`
 * has no panel of its own.
 */
function fake_adapter(can = SWAYNC) {
    const asked = /** @type {string[]} */ ([]);
    const dnd = state(false);
    const common = {
        asked,
        count: state(2),
        dnd,
        can: Object.freeze(can),
        set_dnd: (/** @type {boolean} */ on) => {
            asked.push(`dnd ${on}`);
        },
    };
    if (!can.history) return { ...common, toggle_panel: () => void asked.push('panel') };
    return {
        ...common,
        history: state([{ id: 1 }]),
        dismiss: (/** @type {number} */ id) => void asked.push(`dismiss ${id}`),
        clear: () => void asked.push('clear'),
        invoke: (/** @type {number} */ id, /** @type {string} */ key) =>
            void asked.push(`invoke ${id} ${key}`),
    };
}

let made = 0;
/** A service name each test can have, as a runtime has one `notifications`. */
const unique = () => `notifications_${++made}`;

/** @param {Record<string, ReturnType<typeof fake_adapter>>} adapters */
const on_fake_bus = (adapters) =>
    notifications({
        service: unique(),
        bus: dbus.session,
        name: service.name,
        path: service.path,
        iface: service.name,
        adapters,
        linger: 0,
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
    a.toggle_panel?.();
    await until(() => calls().length === 2);
    assert_eq(calls(), ['-dn', '-t -sw']);
    owner.dispose();
    await assert_drained(before);
});

test('the daemon comes from GetServerInformation, live; an unknown one is unavailable', async () => {
    const adapter = fake_adapter();
    const n = on_fake_bus({ swaync: adapter, mako: fake_adapter(MAKO) });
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
    host.dbus_server('mako');
    host.dbus_own(true);
    await until(() => n.daemon.peek() === 'mako');
    host.dbus_own(false);
    await until(() => n.daemon.peek() === null);
    host.dbus_server('notify-osd');
    host.dbus_own(true);
    await wait(100);
    assert_eq([n.available.peek(), n.daemon.peek()], [false, null], 'no adapter for it');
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
    assert_eq(
        thrown(() => n.toggle_panel()).message.endsWith(': unavailable'),
        true,
        'the service gates its methods',
    );
    host.dbus_own(true);
    await until(() => n.available.peek() === true);
    n.dnd.set(true);
    n.dnd.set(false);
    n.dnd.toggle();
    n.toggle_panel();
    assert_eq(
        full.asked,
        ['dnd true', 'dnd true', 'panel'],
        'a set to the value it has is ignored',
    );
    assert_eq(is_writable(n.dnd), true);
    owner.dispose();
    host.dbus_own(false);
    await settle();

    const limited = on_fake_bus({ swaync: fake_adapter({ ...SWAYNC, panel: false }) });
    const again = reading([limited.available, limited.can, limited.history]);
    host.dbus_own(true);
    await until(() => limited.available.peek() === true);
    assert_eq(limited.can.peek(), { ...SWAYNC, panel: false });
    assert_eq(limited.history.peek(), [], 'no history without the ability');
    assert_eq(
        thrown(() => limited.toggle_panel()).message,
        'notifications: the daemon has no panel',
    );
    assert_eq(thrown(() => limited.clear()).message, 'notifications: the daemon has no dismiss');
    again.dispose();
    host.dbus_own(false);
    await settle();
});

test('a daemon without a panel opens the centre; history, dismiss, clear and invoke pass on', async () => {
    const adapter = fake_adapter(MAKO);
    const centre = /** @type {string[]} */ ([]);
    const n = notifications({
        service: unique(),
        bus: dbus.session,
        name: service.name,
        path: service.path,
        iface: service.name,
        adapters: { mako: adapter },
        linger: 0,
        open_centre: () => void centre.push('centre'),
    });
    host.dbus_server('mako');
    const owner = reading([n.available, n.history]);
    host.dbus_own(true);
    await until(() => n.available.peek() === true);
    assert_eq(n.history.peek(), [{ id: 1 }]);
    n.toggle_panel();
    n.dismiss(1);
    n.clear();
    n.invoke(1, 'default');
    assert_eq([centre, adapter.asked], [['centre'], ['dismiss 1', 'clear', 'invoke 1 default']]);
    owner.dispose();
    host.dbus_own(false);
    host.dbus_server('SwayNotificationCenter');
});

test('two feeds are listed; a restarted history follows the daemon found this run', async () => {
    const n = notifications({
        service: 'notifications_feeds',
        bus: dbus.session,
        name: service.name,
        path: service.path,
        iface: service.name,
        adapters: { swaync: fake_adapter(SWAYNC), mako: fake_adapter(MAKO) },
        linger: 0,
    });
    const feeds = () =>
        Object.fromEntries(
            describe_services()
                .find((s) => s.name === 'notifications_feeds')
                ?.feeds.map((f) => [f.name, f.state]) ?? [],
        );
    assert_eq(feeds(), { daemon: 'stopped', history: 'stopped' });
    host.dbus_server('SwayNotificationCenter');
    host.dbus_own(true);
    const count = reading([n.count]);
    await until(() => n.daemon.peek() === 'swaync');
    assert_eq(feeds(), { daemon: 'running', history: 'stopped' }, 'history only while read');
    count.dispose();
    await until(() => feeds().daemon === 'stopped');
    assert_eq(n.available.peek(), false, 'unavailable while stopped');

    host.dbus_own(false);
    host.dbus_server('mako');
    host.dbus_own(true);
    const history = reading([n.history]);
    await until(() => n.daemon.peek() === 'mako');
    await until(() => JSON.stringify(n.history.peek()) === '[{"id":1}]');
    assert_eq(feeds(), { daemon: 'running', history: 'running' });
    history.dispose();
    host.dbus_own(false);
    host.dbus_server('SwayNotificationCenter');
    await settle();
});

test('the feeds linger after the last reader, then stop', async () => {
    const n = notifications({
        service: 'notifications_linger',
        bus: dbus.session,
        name: service.name,
        path: service.path,
        iface: service.name,
        adapters: { swaync: fake_adapter(SWAYNC) },
        linger: '150ms',
    });
    const daemon = () =>
        describe_services()
            .find((s) => s.name === 'notifications_linger')
            ?.feeds.find((f) => f.name === 'daemon')?.state;
    host.dbus_server('SwayNotificationCenter');
    host.dbus_own(true);
    const count = reading([n.count]);
    await until(() => n.daemon.peek() === 'swaync');
    count.dispose();
    await settle();
    assert_eq(daemon(), 'lingering');
    await until(() => daemon() === 'stopped');
    host.dbus_own(false);
    await settle();
});

test('an app icon: a file:// path decoded, as it is when malformed, else the bell', () => {
    assert_eq(app_icon('file:///icons/my%20app.png'), '/icons/my app.png');
    assert_eq(app_icon('file:///icons/100%.png'), '/icons/100%.png', 'a bad escape is kept');
    assert_eq(
        [app_icon('firefox'), app_icon(null), app_icon('')],
        ['firefox', icon.bell, icon.bell],
    );
});

await run();
