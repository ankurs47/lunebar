// bar.service (services.md, "Custom services"): feeds that run only while read, pending until
// `ready()`, `use()` for methods, and the log source.

import { host } from 'lunebar:/lunebar/core/host.js';
import { log_source } from 'lunebar:/lunebar/reactive/owner.js';
import { is_writable } from 'lunebar:/lunebar/reactive/signal.js';
import { configure_custom_service, describe_services } from 'lunebar:/lunebar/services/custom.js';
import { derive, effect, on_cleanup, service, state, ws } from 'lunebar';
import { assert_eq, run, settle, test, thrown, until, wait } from '../harness.js';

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

test('feed signals are read-only to a reader; a state the service returns stays writable', () => {
    const made = service('readonly_service', ({ feed }) => {
        const f = feed('numbers', ({ ready }) => ready());
        return { fed: f.state(1), own: state(2) };
    });
    assert_eq([is_writable(made.fed), is_writable(made.own)], [false, true]);
    assert_eq(/** @type {{ set?: unknown }} */ (made.fed).set, undefined);
});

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

test('a signal is pending until an async ready, then takes its init', async () => {
    const made = service('async_ready_service', ({ feed }) => {
        const f = feed('late', ({ ready }) => {
            setTimeout(ready, 20);
        });
        return { value: f.state('init') };
    });
    effect(() => made.value.get());
    assert_eq(made.value.pending.get(), true, 'pending before ready');
    await wait(60);
    assert_eq([made.value.pending.get(), made.value.peek()], [false, 'init']);
});

test('use() while lingering holds the feed for a whole linger', async () => {
    const { made, counts } = counted('lingering_use_service', { linger: '100ms' });
    const stop = effect(() => made.count.get());
    stop();
    await wait(70);
    await made.connect();
    await wait(70);
    assert_eq(counts.stops, 0, 'the earlier linger would have ended by now');
    await wait(100);
    assert_eq(counts.stops, 1);
});

test('a late ready from a stopped run does not mark the next run fresh', async () => {
    /** @type {(() => void)[]} */
    const readies = [];
    let runs = 0;
    const made = service('stale_ready_service', ({ feed }) => {
        const f = feed(
            'slow',
            ({ ready }) => {
                runs++;
                readies.push(ready);
            },
            { linger: 0 },
        );
        return { value: f.state(1), connect: () => f.use() };
    });
    const stop = effect(() => made.value.get());
    stop();
    await settle();
    readies[0]();
    /** @type {boolean} */
    let used = false;
    const pending = made.connect().then(() => (used = true));
    await wait(20);
    assert_eq([runs, used], [2, false], 'use() waits for the second run');
    readies[1]();
    await pending;
});

test('methods throw while available is false, and run under their caller', async () => {
    const made = service('gated_service', ({ available }) => {
        available.set(false);
        return { source: () => log_source(), value: 3, later: async () => 1 };
    });
    const rejected = await made.later().then(
        () => null,
        (e) => e.message,
    );
    assert_eq(rejected, 'gated_service: unavailable', 'an async method rejects');
    assert_eq(
        msg(() => made.source()),
        'gated_service: unavailable',
    );
    assert_eq(made.value, 3, 'only methods are gated');
    made.available.set(true);
    assert_eq(made.source(), log_source(), 'logged under the caller, not the service');
});

test('available can be set, and family works in setup', () => {
    const made = service('family_service', ({ available, family }) => {
        available.set(false);
        return { square: family((/** @type {number} */ n) => derive(() => n * n)) };
    });
    const square = made.square(3);
    effect(() => square.get());
    assert_eq([made.available.get(), square.peek()], [false, 9]);
});

test('a failed setup frees its name, and a bad feed is refused', () => {
    assert_eq(
        msg(() =>
            service('erroring_service', () => {
                throw new Error('boom');
            }),
        ),
        'boom',
    );
    service('erroring_service', () => ({}));
    assert_eq(
        msg(() => service('arrays_service', () => /** @type {any} */ ([]))).includes('an object'),
        true,
    );
    assert_eq(
        msg(() => service('null_service', () => /** @type {any} */ (null))).includes('an object'),
        true,
    );
    const bad_feed = (/** @type {[any, any, any?]} */ ...args) =>
        msg(() =>
            service('bad_feed', ({ feed }) => ({
                f: feed(...args),
            })),
        );
    assert_eq(bad_feed(1, () => {}).includes('name'), true);
    assert_eq(bad_feed('x', 3).includes('start'), true);
    assert_eq(bad_feed('x', () => {}, { speed: 1 }).includes('not an option'), true);
});

test('peek and a read outside a computation run the feed for a linger', async () => {
    const { made, counts } = counted('peeked_service', { linger: '40ms' });
    made.count.peek();
    await wait(10);
    assert_eq(counts.starts, 1, 'a peek starts it');
    made.count.get();
    await wait(10);
    assert_eq(counts.starts, 1, 'a read outside a computation joins the run');
    await wait(120);
    assert_eq(counts.stops, 1, 'and it stops after the linger');
});

test('a feed updating its own signal does not keep itself running', async () => {
    /** @type {{ bump: () => void }} */
    const bumper = { bump: () => {} };
    let stops = 0;
    const made = service('self_update_service', ({ feed }) => {
        const f = feed(
            'ticks',
            ({ ready }) => {
                bumper.bump = () => made_count.update((n) => n + 1);
                on_cleanup(() => stops++);
                ready();
            },
            { linger: '60ms' },
        );
        const made_count = f.state(0);
        return { count: made_count };
    });
    effect(() => made.count.get())();
    await settle();
    for (let i = 0; i < 6; i++) {
        bumper.bump();
        await wait(20);
    }
    assert_eq(stops, 1, 'stopped after its linger despite the updates');
});

test("a service reads the config's options for it, {} until given", () => {
    /** @type {any} */
    let seen = null;
    service('with_options', ({ options }) => {
        seen = options;
        return {};
    });
    assert_eq(seen.peek(), {});
    assert_eq(configure_custom_service('with_options', { url: 'ws://x' }), true);
    assert_eq(seen.peek(), { url: 'ws://x' });
    assert_eq(msg(() => configure_custom_service('with_options', 3)).includes('an object'), true);
    assert_eq(configure_custom_service('not_custom', {}), false);
});

test('the last error a service logged is listed with it, first line only', async () => {
    const made = service('last_error_service', ({ feed }) => {
        const f = feed('socket', () => {
            throw new Error('the socket broke\nsecond line');
        });
        return { value: f.state(1) };
    });
    const listed = () => describe_services().find((s) => s.name === 'last_error_service');
    assert_eq(listed()?.last_error, null, 'none before anything failed');
    effect(() => made.value.get());
    await settle();
    const error = listed()?.last_error;
    assert_eq(error?.text.includes('Error: the socket broke'), true, `${error?.text}`);
    assert_eq(error?.text.includes('second line'), false);
    assert_eq(typeof error?.at, 'number');
    assert_eq(describe_services().find((s) => s.name === 'first_service')?.last_error, null);
});

test("a service's WebSocket closing abnormally is its last error, and so are async failures", async () => {
    /** @type {import('lunebar').WebSocket | null} */
    let socket = null;
    const made = service('socket_error_service', ({ feed }) => {
        const f = feed(
            'socket',
            ({ ready }) => {
                socket = ws(`${host.http_server().replace('http', 'ws')}/ws`, {
                    on_open: () => ready(),
                    // Rejects after the callback returned, outside any step of it.
                    on_message: function* () {
                        yield Promise.resolve();
                        throw new Error('late failure');
                    },
                });
            },
            { linger: 0 },
        );
        return { value: f.state(1) };
    });
    const listed = () => describe_services().find((s) => s.name === 'socket_error_service');
    effect(() => made.value.get());
    await until(() => socket?.connected.peek() === true);
    host.ws_close(4000);
    const mentions = (/** @type {string} */ text) =>
        Boolean(listed()?.last_error?.text.includes(text));
    await until(() => mentions('closed with 4000'));
    await until(() => socket?.connected.peek() === true, 5000);
    host.ws_push('x');
    await until(() => mentions('late failure'));
});

await run();
