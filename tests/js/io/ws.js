// bar.ws (api.md, "Network") against the test server's `/ws`, which echoes each message.
import { callback_count, host } from 'lunebar:/lunebar/core/host.js';
import { Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { ws } from 'lunebar';
import { assert_eq, live, rejection, run, settle, test, until, wait } from '../harness.js';

const url = `${host.http_server().replace('http', 'ws')}/ws`;

const live_sockets = () => live('websockets');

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
    assert_eq(host.http_hits().at(-1)?.headers['x-key'], 'k');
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

test('wait takes the first message its match accepts, before on_message', async () => {
    const owner = new Owner();
    /** @type {unknown[]} */
    const got = [];
    /** @type {any} */
    let authed = null;
    const socket = owner.run(() =>
        ws(url, {
            /** @returns {Generator<Promise<unknown>, void, any>} */
            *on_open(/** @type {import('lunebar:/lunebar/io/ws.js').WebSocket} */ s) {
                s.send({ type: 'auth', token: 't' });
                authed = yield s.wait((/** @type {any} */ m) => m.type === 'auth');
            },
            on_message: (/** @type {unknown} */ msg) => got.push(msg),
        }),
    );
    await until(() => authed !== null);
    assert_eq([authed.token, got.length], ['t', 0]);
    socket.send({ type: 'other' });
    await until(() => got.length === 1);
    owner.dispose();
});

test('wait times out, and rejects when the connection closes', async () => {
    const owner = new Owner();
    const socket = owner.run(() => ws(url));
    await until(() => socket.connected.peek());
    const late = await rejection(owner.run(() => socket.wait(() => false, { timeout: '20ms' })));
    assert_eq(late.message, `ws ${url}: no matching message in 0.02 s`);
    const closed = owner.run(() => socket.wait(() => false));
    host.ws_close(4000);
    assert_eq((await rejection(closed)).message, `ws ${url}: the connection closed`);
    owner.dispose();
});

test('unsubscribe sends its message with a request id of its own', async () => {
    const owner = new Owner();
    /** @type {any[]} */
    const got = [];
    const socket = owner.run(() =>
        ws(url, {
            unsubscribe: (/** @type {number} */ id) => ({ type: 'unsubscribe', subscription: id }),
            on_message: (/** @type {unknown} */ msg) => got.push(msg),
        }),
    );
    const sub = owner.run(() => socket.subscribe({ type: 'events' }, () => {}));
    const first = await sub.ready;
    sub.close();
    const sent = await socket.wait((/** @type {any} */ m) => m.type === 'unsubscribe');
    assert_eq(sent.subscription, first.id);
    assert_eq(typeof sent.id, 'number');
    assert_eq(sent.id !== first.id, true);
    owner.dispose();
});

test("an unsubscribe's reply doesn't reach on_message, and a non-object message goes as is", async () => {
    const owner = new Owner();
    /** @type {any[]} */
    const got = [];
    let array = false;
    const socket = owner.run(() =>
        ws(url, {
            unsubscribe: (/** @type {number} */ id) =>
                array ? ['unsubscribe', id] : { type: 'unsubscribe', subscription: id },
            on_message: (/** @type {unknown} */ msg) => got.push(msg),
        }),
    );
    owner.run(() => socket.subscribe({ type: 'events' }, () => {})).close();
    await until(() => socket.connected.peek());
    const sub = owner.run(() => socket.subscribe({ type: 'events' }, () => {}));
    await sub.ready;
    sub.close();
    // The echo comes back in order: the probe after it shows it was taken.
    socket.send('probe');
    await until(() => got.length > 0);
    assert_eq(got, ['probe']);
    // Closed by its owner's disposal, as a dropdown closing does: the reply is still taken.
    const closing = new Owner();
    const third = closing.run(() => socket.subscribe({ type: 'events' }, () => {}));
    await third.ready;
    closing.dispose();
    socket.send('probe2');
    await until(() => got.length > 1);
    assert_eq(got, ['probe', 'probe2']);
    array = true;
    const second = owner.run(() => socket.subscribe({ type: 'events' }, () => {}));
    const reply = await second.ready;
    second.close();
    socket.send('probe');
    await until(() => got.length > 2);
    assert_eq(got[2], ['unsubscribe', reply.id], 'an array is sent without an id of its own');
    owner.dispose();
});

test('a request with pick resolves with the reduced reply; a bad program rejects', async () => {
    const owner = new Owner();
    const socket = owner.run(() => ws(url));
    await until(() => socket.connected.peek());
    const picked = await socket.request({ data: { a: 1, b: 2 } }, { pick: '.data.a' });
    assert_eq(picked, 1);
    const failure = await rejection(socket.request({ data: 1 }, { pick: '.data | error("no")' }));
    assert_eq(failure.message.startsWith('pick: '), true);
    owner.dispose();
});

test('a subscription with pick gets the reduced messages, and none that produce nothing', async () => {
    const owner = new Owner();
    /** @type {unknown[]} */
    const got = [];
    const socket = owner.run(() => ws(url));
    const sub = owner.run(() =>
        socket.subscribe({ type: 'events' }, (m) => got.push(m), { pick: 'select(.n > 1) | .n' }),
    );
    const first = await sub.ready;
    assert_eq(first.type, 'events', 'ready is the reply as sent');
    for (const n of [1, 2, 3]) host.ws_push(JSON.stringify({ id: first.id, n }));
    await until(() => got.length === 2);
    assert_eq(got, [2, 3]);
    owner.dispose();
});

test('nothing picked reaches a subscription after it is closed', async () => {
    const owner = new Owner();
    /** @type {unknown[]} */
    const got = [];
    const socket = owner.run(() => ws(url));
    /** @type {{ close: () => void, ready: Promise<any> } | null} */
    let sub = null;
    // Closed from its own callback, with the next message already queued behind it.
    sub = owner.run(() =>
        socket.subscribe(
            { type: 'events' },
            (m) => {
                got.push(m);
                if (m === 1) sub?.close();
            },
            { pick: 'select(.n) | .n' },
        ),
    );
    const first = await sub.ready;
    for (const n of [1, 2, 3]) host.ws_push(JSON.stringify({ id: first.id, n }));
    await until(() => got.length >= 1);
    await wait(100);
    assert_eq(got, [1]);
    owner.dispose();
});

/**
 * Runs `fn`, counting the JSON.parse calls on text with `marker` in it.
 *
 * @param {string} marker
 * @param {() => Promise<void>} fn
 */
async function parses_of(marker, fn) {
    const real = JSON.parse;
    let count = 0;
    JSON.parse = (/** @type {string} */ text, ...rest) => {
        if (typeof text === 'string' && text.includes(marker)) count++;
        return real(text, ...rest);
    };
    try {
        await fn();
    } finally {
        JSON.parse = real;
    }
    return count;
}

test('a message a pick reduces is not parsed on the main thread, unless a wait is pending', async () => {
    const owner = new Owner();
    /** @type {unknown[]} */
    const got = [];
    const socket = owner.run(() => ws(url));
    const sub = owner.run(() =>
        socket.subscribe({ type: 'events' }, (m) => got.push(m), { pick: 'select(.n) | .n' }),
    );
    const first = await sub.ready;
    const blob = JSON.stringify({ id: first.id, n: 1, rows: 'MARKER'.repeat(100) });
    assert_eq(
        await parses_of('MARKER', async () => {
            host.ws_push(blob);
            await until(() => got.length === 1);
        }),
        0,
        'picked without a parse',
    );
    assert_eq(got, [1]);
    const waiting = socket.wait((/** @type {any} */ m) => m.n === 'never', { timeout: 5 });
    waiting.catch(() => {});
    assert_eq(
        await parses_of('MARKER', async () => {
            host.ws_push(blob);
            await until(() => got.length === 2);
        }),
        1,
        'parsed for the wait, once',
    );
    owner.dispose();
});

test('a message over max_message_size closes the connection', async () => {
    const owner = new Owner();
    const socket = owner.run(() => ws(url, { max_message_size: 1000 }));
    await until(() => socket.connected.peek());
    host.ws_push('x'.repeat(2000));
    await until(() => !socket.connected.peek());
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
    await settle();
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

test('a wait or request under a disposed owner rejects before anything is registered', async () => {
    const owner = new Owner();
    const socket = owner.run(() => ws(url));
    await until(() => socket.connected.peek());
    const gone = new Owner();
    gone.dispose();
    const wait_error = await rejection(gone.run(() => socket.wait(() => false)));
    const request_error = await rejection(gone.run(() => socket.request({ type: 'x' })));
    assert_eq([wait_error.name, request_error.name], ['AbortError', 'AbortError']);
    owner.dispose();
});

test('a subscription made under a disposed owner is closed, and sends nothing', async () => {
    const owner = new Owner();
    const socket = owner.run(() => ws(url));
    await until(() => socket.connected.peek());
    const gone = new Owner();
    gone.dispose();
    const sub = gone.run(() => socket.subscribe({ type: 'events' }, () => {}));
    assert_eq((await rejection(sub.ready)).name, 'AbortError');
    sub.close();
    owner.dispose();
});

test('ws.close() and a disposed owner both reject a wait still pending', async () => {
    const owner = new Owner();
    const closing = owner.run(() => ws(url));
    await until(() => closing.connected.peek());
    const first = owner.run(() => closing.wait(() => false));
    closing.close();
    assert_eq((await rejection(first)).message, `ws ${url}: the connection closed`);
    const outer = new Owner();
    const inner = outer.run(() => ws(url));
    await until(() => inner.connected.peek());
    const second = owner.run(() => inner.wait(() => false));
    outer.dispose();
    assert_eq((await rejection(second)).message, `ws ${url}: the connection closed`);
    owner.dispose();
});

await run();
