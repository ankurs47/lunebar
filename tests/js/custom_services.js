// bar.service (services.md, "Custom services"): feeds that run only while read, pending until
// `ready()`, `use()` for methods, and the log source.

import { describe_services } from 'lunebar:/lunebar/custom_service.js';
import { log_source } from 'lunebar:/lunebar/owner.js';
import { derive, effect, on_cleanup, service } from 'lunebar';
import { assert_eq, run, settle, test, thrown, wait } from './harness.js';

/** @param {() => unknown} fn */
const msg = (fn) => thrown(fn).message;

/**
 * A service with one feed, counting starts and stops.
 *
 * @param {string} name
 * @param {{ linger?: string }} [opts]
 */
function counted(name, opts = {}) {
    const counts = { starts: 0, stops: 0, source: '' };
    const made = service(name, ({ feed }) => {
        const socket = feed(
            'socket',
            ({ ready }) => {
                counts.starts++;
                counts.source = log_source();
                on_cleanup(() => counts.stops++);
                ready();
            },
            opts,
        );
        return { count: socket.state(7), connect: () => socket.use() };
    });
    return { made, counts };
}

test('a feed runs while one of its signals is read, and stops after the linger', async () => {
    const { made, counts } = counted('first_service', { linger: '50ms' });
    assert_eq(counts.starts, 0, 'declared, not started');
    const stop = effect(() => made.count.get());
    assert_eq([counts.starts, made.count.peek()], [1, 7]);
    stop();
    await settle();
    assert_eq(counts.stops, 0, 'lingers');
    await wait(120);
    assert_eq(counts.stops, 1);
    assert_eq(counts.source, 'first_service', 'its code logs under its name');
});

test('a signal is pending until ready, and what the feed set stays', async () => {
    const made = service('pending_service', ({ feed }) => {
        const f = feed('numbers', ({ ready }) => {
            made_a.set(1);
            ready();
        });
        const made_a = f.state(0);
        const untouched = f.state('none');
        return { a: made_a, untouched };
    });
    const seen = derive(() => [made.a.get(), made.untouched.get()]);
    effect(() => seen.get());
    assert_eq(seen.peek(), [1, 'none']);
});

test('available is true unless the service says otherwise', () => {
    const made = service('available_service', () => ({}));
    assert_eq(made.available.get(), true);
});

test('use() runs the feed until it is ready', async () => {
    const { made, counts } = counted('use_service', { linger: '20ms' });
    await made.connect();
    assert_eq(counts.starts, 1, 'started with no reader');
    await wait(80);
    assert_eq(counts.stops, 1, 'and stopped after its linger');
});

test('a bad name or setup is refused at the call', () => {
    const none = () => ({});
    assert_eq(msg(() => service('Not Snake', none)).includes("isn't snake_case"), true);
    assert_eq(msg(() => service('config', none)).includes('exists'), true);
    service('twice_service', none);
    assert_eq(msg(() => service('twice_service', none)).includes('exists'), true);
    assert_eq(
        msg(() => service('no_setup', /** @type {any} */ (3))).includes('expected a function'),
        true,
    );
    assert_eq(
        msg(() => service('not_object', () => /** @type {any} */ (3))).includes('an object'),
        true,
    );
    assert_eq(msg(() => service('clash', () => ({ available: 1 }))).includes('available'), true);
});

test('the listing shows each feed running, lingering and stopped', async () => {
    const { made, counts } = counted('listed_service', { linger: '60ms' });
    const feeds = () =>
        describe_services()
            .find((s) => s.name === 'listed_service')
            ?.feeds.map((f) => [f.name, f.state, f.readers]);
    assert_eq(feeds(), [['socket', 'stopped', 0]]);
    const stop = effect(() => made.count.get());
    assert_eq(feeds(), [['socket', 'running', 1]]);
    stop();
    await settle();
    assert_eq(feeds(), [['socket', 'lingering', 0]]);
    await wait(120);
    assert_eq([feeds(), counts.stops], [[['socket', 'stopped', 0]], 1]);
});

await run();
