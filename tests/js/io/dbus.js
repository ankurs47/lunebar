// bar.dbus (api.md, "D-Bus") against the test service on a private bus (host::fake_bus):
// `org.lunebar.Test` with Add, Pair, Emit (sends Ping) and Fail, a writable Count and a Name.
import { callback_count, host, request } from 'lunebar:/lunebar/core/host.js';
import { Owner, root } from 'lunebar:/lunebar/reactive/owner.js';
import { is_writable } from 'lunebar:/lunebar/reactive/signal.js';
import { dbus } from 'lunebar';
import { assert_eq, live, rejection, run, test, thrown, until, wait } from '../harness.js';

/** @type {{ name: string, path: string, manager: string }} */
const service = await request(root, 'dbus_service');
const bus = dbus.session;

const live_handles = () => live('dbus');

test('watch_name follows the owner', async () => {
    const owner = new Owner();
    const owned = owner.run(() => bus.watch_name(service.name));
    await wait(50);
    assert_eq(owned.peek(), false);
    host.dbus_own(true);
    await until(() => owned.peek() === true);
    owner.dispose();
});

test('a proxy calls with plain values and keeps properties current', async () => {
    const owner = new Owner();
    const p = await owner.run(() => bus.proxy(service.name));
    const count = p.prop('Count');
    assert_eq(count.get(), 0);
    assert_eq(p.prop('Name').get(), 'test');
    assert_eq(await owner.run(() => p.call('Add', 2, 3)), 5);
    assert_eq(JSON.stringify(await owner.run(() => p.call('Pair', 'abc'))), '["abc",3]');
    assert_eq(await owner.run(() => p.call('Emit', 'x')), undefined);
    assert_eq(is_writable(count), true);
    await owner.run(() => count.set(4));
    await until(() => count.get() === 4);
    await owner.run(() => count.update((n) => n + 1));
    await until(() => count.get() === 5);
    host.dbus_count(7);
    await until(() => count.get() === 7);
    owner.dispose();
});

test('on gets signals until its owner is disposed', async () => {
    const owner = new Owner();
    const p = await owner.run(() => bus.proxy(service.name));
    /** @type {unknown[]} */
    const pings = [];
    const listening = new Owner(owner);
    listening.run(() => p.on('Ping', (/** @type {string} */ text) => pings.push(text)));
    await owner.run(() => p.call('Emit', 'one'));
    await until(() => pings.length === 1);
    listening.dispose();
    await owner.run(() => p.call('Emit', 'two'));
    await wait(50);
    assert_eq(JSON.stringify(pings), '["one"]');
    owner.dispose();
});

test('failures reject with the reason', async () => {
    const owner = new Owner();
    const p = await owner.run(() => bus.proxy(service.name, { path: service.path }));
    assert_eq((await rejection(owner.run(() => p.call('Fail')))).message, 'it failed');
    const short = await rejection(owner.run(() => p.call('Add', 1)));
    assert_eq(short.message, 'Add: takes 2 arguments, not 1');
    const read_only = await rejection(owner.run(() => p.prop('Name').set('x')));
    assert_eq(read_only.message, "Name isn't a writable property");
    owner.dispose();
});

test('properties empty while the name has no owner', async () => {
    const owner = new Owner();
    const p = await owner.run(() => bus.proxy(service.name));
    const name = p.prop('Name');
    host.dbus_own(false);
    await until(() => name.get() === null);
    host.dbus_own(true);
    await until(() => name.get() === 'test');
    owner.dispose();
});

test('objects gives the tree, picked, and follows it', async () => {
    const owner = new Owner();
    const pick = `map_values(.["${service.name}"].Count)`;
    const tree = owner.run(() => bus.objects(service.name, service.manager, { pick }));
    await until(() => tree.peek() !== null);
    host.dbus_count(1);
    await until(() => tree.peek()?.[service.path] === 1);
    assert_eq(JSON.stringify(tree.peek()), `{"${service.path}":1}`);
    owner.dispose();
});

test('a pick that fails leaves the tree as it was', async () => {
    const before = live_handles();
    const owner = new Owner();
    const tree = owner.run(() => bus.objects(service.name, service.manager, { pick: '.[' }));
    await until(() => live_handles() === before + 1);
    await wait(50);
    assert_eq(tree.peek(), null);
    owner.dispose();
    assert_eq(live_handles(), before);
});

test('everything closes with its owner', async () => {
    const before = { handles: live_handles(), callbacks: callback_count() };
    const owner = new Owner();
    await owner.run(() => bus.proxy(service.name));
    owner.run(() => bus.watch_name(service.name));
    const tree = owner.run(() => bus.objects(service.name, service.manager));
    await until(() => tree.peek() !== null);
    assert_eq(live_handles(), before.handles + 3);
    owner.dispose();
    assert_eq(live_handles(), before.handles, 'freed');
    assert_eq(callback_count(), before.callbacks, 'callbacks forgotten');
});

test('bad arguments throw at the call, and bar.dbus is frozen', async () => {
    const owner = new Owner();
    const p = await owner.run(() => bus.proxy(service.name));
    for (const bad of [
        () => bus.watch_name(/** @type {any} wrong on purpose */ (7)),
        () => bus.proxy(/** @type {any} */ (7)),
        () => bus.objects(/** @type {any} */ (7), '/'),
        () => bus.objects(service.name, /** @type {any} */ (5)),
        () => p.on(/** @type {any} */ (7), () => {}),
        () => p.prop(/** @type {any} */ (1)),
        () => p.call(/** @type {any} */ (null)),
        () => p.on('Ping', /** @type {any} */ ('not a function')),
    ]) {
        assert_eq(thrown(bad).message.includes('expected'), true, 'a message naming the argument');
    }
    const frozen = [dbus, dbus.system, dbus.session].map((b) => Object.isFrozen(b));
    assert_eq(frozen, [true, true, true], 'frozen');
    owner.dispose();
});

await run();
