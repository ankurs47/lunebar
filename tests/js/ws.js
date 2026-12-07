// bar.ws (api.md, "Network") against the test server's `/ws`, which echoes each message.
import { callback_count, host } from 'lunebar:/lunebar/host.js';
import { Owner } from 'lunebar:/lunebar/owner.js';
import { ws } from 'lunebar';
import { assert_eq, run, test, wait } from './harness.js';

const url = `${host.http_server().replace('http', 'ws')}/ws`;

/**
 * Waits until `done()` holds, for at most `ms`.
 *
 * @param {() => boolean} done
 * @param {number} [ms]
 */
async function until(done, ms = 3000) {
    for (let waited = 0; !done(); waited += 10) {
        if (waited > ms) throw new Error('timed out waiting');
        await wait(10);
    }
}

/** How many WebSocket connections the bridge holds. */
function live_sockets() {
    return host.handle_counts().websockets ?? 0;
}

/** @param {Promise<unknown>} promise */
async function rejection(promise) {
    try {
        await promise;
    } catch (e) {
        return /** @type {Error} */ (e);
    }
    throw new Error('expected a rejection');
}

test('connects, sends and gets messages, parsed when JSON', async () => {
    const owner = new Owner();
    /** @type {unknown[]} */
    const got = [];
    const socket = owner.run(() =>
        ws(url, {
            headers: { 'X-Key': 'k' },
            on_message: (/** @type {unknown} */ msg) => got.push(msg),
        }),
    );
    await until(() => socket.connected.peek());
    socket.send({ hello: 1 });
    socket.send('plain');
    await until(() => got.length === 2);
    host.ws_push('[1,2]');
    await until(() => got.length === 3);
    assert_eq(JSON.stringify(got), '[{"hello":1},"plain",[1,2]]');
    assert_eq(host.http_hits().at(-1).headers['x-key'], 'k');
    owner.dispose();
});

test('request resolves with the reply that carries its id', async () => {
    const owner = new Owner();
    const socket = owner.run(() => ws(url, { request_id: 'seq' }));
    await until(() => socket.connected.peek());
    const [a, b] = await owner.run(() =>
        Promise.all([socket.request({ type: 'a' }), socket.request({ type: 'b' })]),
    );
    assert_eq(a.type, 'a');
    assert_eq(b.type, 'b');
    assert_eq(a.seq !== b.seq, true, 'distinct ids');
    owner.dispose();
});

test('a subscription gets its replies, waits for on_open, and is sent again on reconnect', async () => {
    const owner = new Owner();
    let opens = 0;
    /** @type {any[]} */
    const replies = [];
    const socket = owner.run(() =>
        ws(url, {
            *on_open() {
                opens++;
                yield wait(20);
            },
        }),
    );
    const sub = owner.run(() =>
        socket.subscribe({ type: 'events' }, (/** @type {any} */ r) => replies.push(r)),
    );
    assert_eq((await sub.ready).type, 'events');
    assert_eq(replies.length, 1);
    host.ws_close(4000);
    await until(() => replies.length === 2);
    assert_eq(opens, 2, 'on_open ran again first');
    sub.close();
    owner.dispose();
});

test('a pending request rejects when the connection closes', async () => {
    const owner = new Owner();
    const socket = owner.run(() => ws(url));
    await until(() => socket.connected.peek());
    // The server doesn't answer `silent` messages.
    const pending = owner.run(() => socket.request({ type: 'silent' }, { timeout: '5s' }));
    host.ws_close(4000);
    const e = await rejection(pending);
    assert_eq(e.message, `ws ${url}: the connection closed`);
    owner.dispose();
});

test('a request while disconnected is a rejection, not a throw', async () => {
    const owner = new Owner();
    const socket = owner.run(() => ws('ws://127.0.0.1:1/'));
    const e = await rejection(owner.run(() => socket.request({ type: 'x' })));
    assert_eq(e.message, 'ws ws://127.0.0.1:1/: not connected');
    owner.dispose();
});

test('ready rejects with AbortError when closed before the first reply', async () => {
    const owner = new Owner();
    const socket = owner.run(() => ws(url));
    const sub = owner.run(() => socket.subscribe({ type: 'silent' }, () => {}));
    sub.close();
    assert_eq((await rejection(sub.ready)).name, 'AbortError');
    const by_owner = owner.run(() => socket.subscribe({ type: 'silent' }, () => {}));
    owner.dispose();
    assert_eq((await rejection(by_owner.ready)).name, 'AbortError');
});

test('a request with no reply times out', async () => {
    const owner = new Owner();
    const socket = owner.run(() => ws(url));
    await until(() => socket.connected.peek());
    const e = await rejection(
        owner.run(() => socket.request({ type: 'silent' }, { timeout: 0.05 })),
    );
    assert_eq(e.message, `ws ${url}: no reply in 0.05 s`);
    owner.dispose();
});

test('closing with its owner frees the connection and its callbacks', async () => {
    const before = { sockets: live_sockets(), callbacks: callback_count() };
    const owner = new Owner();
    const socket = owner.run(() => ws(url));
    await until(() => socket.connected.peek());
    assert_eq(live_sockets(), before.sockets + 1);
    owner.dispose();
    await wait(20);
    assert_eq(live_sockets(), before.sockets, 'closed');
    assert_eq(socket.connected.peek(), false);
    assert_eq(callback_count(), before.callbacks, 'callbacks forgotten');
});

await run();
