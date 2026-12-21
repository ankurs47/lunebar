// bar.http (api.md, "Network") against the local test server.
import { callback_count, host } from 'lunebar:/lunebar/core/host.js';
import { Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { all, effect, HttpError, http, poll } from 'lunebar';
import { assert_eq, rejection, run, settle, test, thrown, wait } from '../harness.js';

const base = host.http_server();

/** @returns {import('lunebar:/lunebar/generated/host_functions.js').HttpHit} */
function last_hit() {
    const hit = host.http_hits().at(-1);
    if (!hit) throw new Error('no request reached the server');
    return hit;
}

test('get reads status, headers and a lazily parsed body', async () => {
    host.http_route('/user', { headers: { 'X-Rate': '5' }, body: '{"login":"a"}' });
    const r = await http.get(`${base}/user`);
    assert_eq(r.status, 200);
    assert_eq(r.ok, true);
    assert_eq(r.headers['x-rate'], '5');
    assert_eq(/** @type {{ login: string }} */ (r.json).login, 'a');
    assert_eq(last_hit().method, 'GET');
});

test('the query is encoded and repeats arrays', async () => {
    host.http_route('/q', { body: '' });
    await http.get(`${base}/q?a=1`, { query: { q: 'a b', tag: ['x', 'y'], none: null } });
    assert_eq(last_hit().query, 'a=1&q=a%20b&tag=x&tag=y');
});

test('json is sent as JSON with its content type', async () => {
    host.http_route('/items', { status: 201, body: '{}' });
    const r = await http.post(`${base}/items`, { json: { name: 'x' }, headers: { 'X-Key': 'k' } });
    assert_eq(r.status, 201);
    const hit = last_hit();
    assert_eq(hit.method, 'POST');
    assert_eq(hit.body, '{"name":"x"}');
    assert_eq(hit.headers['content-type'], 'application/json');
    assert_eq(hit.headers['x-key'], 'k');
});

test('a status outside 2xx rejects with HttpError, unless check is false', async () => {
    host.http_route('/secret', { status: 403, body: 'no' });
    const e = await rejection(http.get(`${base}/secret?key=hidden`));
    if (!(e instanceof HttpError)) throw new Error(`expected an HttpError, got ${e}`);
    assert_eq([e.status, e.reason], [403, '403 Forbidden']);
    assert_eq(e.response.text, 'no');
    assert_eq(e.message.includes('hidden'), false, 'the query stays out of the message');
    const r = await http.get(`${base}/secret`, { check: false });
    assert_eq(r.ok, false);
});

test('pick reduces a 2xx body into picked', async () => {
    host.http_route('/rows', { body: '[{"id":1},{"id":2}]' });
    const r = await http.get(`${base}/rows`, { pick: 'map(.id)' });
    assert_eq(JSON.stringify(r.picked), '[1,2]');
    assert_eq(r.text, '');
});

test('json and text resolve with the body, and reject outside 2xx', async () => {
    host.http_route('/body', { body: '{"rows":[{"id":1},{"id":2}]}' });
    assert_eq(await http.json(`${base}/body`), { rows: [{ id: 1 }, { id: 2 }] });
    assert_eq(await http.json(`${base}/body`, { pick: '.rows | map(.id)' }), [1, 2]);
    assert_eq(await http.text(`${base}/body`, { query: { a: 1 } }), '{"rows":[{"id":1},{"id":2}]}');
    assert_eq(last_hit().query, 'a=1');
    await http.json(`${base}/body`, { method: 'post', json: {} });
    assert_eq(last_hit().method, 'POST');
    host.http_route('/gone', { status: 404, body: '' });
    assert_eq((await rejection(http.json(`${base}/gone`))) instanceof HttpError, true);
    assert_eq((await rejection(http.text(`${base}/gone`))) instanceof HttpError, true);
});

test('json and text always check, and only json picks', () => {
    // @ts-expect-error: not an option of http.json, on purpose
    const check = thrown(() => http.json(`${base}/x`, { check: false })).message;
    // @ts-expect-error: not an option of http.text, on purpose
    const pick = thrown(() => http.text(`${base}/x`, { pick: '.' })).message;
    assert_eq(
        [check.startsWith('bar.http.json:'), pick.startsWith('bar.http.text:')],
        [true, true],
    );
});

test('body and json together are refused', async () => {
    const { message } = thrown(() => http.post(`${base}/x`, { body: 'a', json: {} }));
    assert_eq(message, 'bar.http.post: give body or json, not both');
});

test('a URL that is not http(s) throws', () => {
    assert_eq(
        thrown(() => http.get('/api')).message,
        'bar.http.get: the URL: expected an http:// or https:// URL, got the string "/api"',
    );
});

test('a request rejects with AbortError when its owner goes, leaving nothing behind', async () => {
    host.http_route('/slow', { body: '' });
    const before = { tasks: host.handle_counts().tasks ?? 0, callbacks: callback_count() };
    const owner = new Owner();
    const pending = owner.run(() => http.get(`${base}/slow`));
    owner.dispose();
    assert_eq((await rejection(pending)).name, 'AbortError');
    await settle();
    assert_eq(host.handle_counts().tasks ?? 0, before.tasks, 'the request task is freed');
    assert_eq(callback_count(), before.callbacks, 'its callback is forgotten');
});

test('X-Poll-Interval stretches the poll that made the request', async () => {
    host.http_route('/events', { headers: { 'X-Poll-Interval': '60' }, body: '1' });
    host.http_route('/eager', { headers: { 'X-Poll-Interval': '0.01' }, body: '1' });
    const before = host.http_hits().length;
    // The larger interval holds, whatever order the run's responses come in.
    const p = poll(
        '20ms',
        /** @returns {Generator<Promise<unknown>, unknown, unknown>} */
        function* () {
            yield http.get(`${base}/events`);
            return yield http.get(`${base}/eager`);
        },
    );
    const stop = effect(() => p.get());
    await settle();
    await wait(100);
    stop();
    assert_eq(host.http_hits().length - before, 2, 'one run in 100 ms');
});

test('an X-Poll-Interval that is not a finite number is ignored', async () => {
    host.http_route('/forever', { headers: { 'X-Poll-Interval': 'Infinity' }, body: '1' });
    const before = host.http_hits().length;
    const p = poll(
        '20ms',
        /** @returns {Generator<Promise<unknown>, unknown, unknown>} */
        function* () {
            return yield http.get(`${base}/forever`);
        },
    );
    const stop = effect(() => p.get());
    await settle();
    await wait(100);
    stop();
    assert_eq(host.http_hits().length - before > 1, true, 'the poll keeps its own interval');
});

test('X-Poll-Interval reaches its poll from inside bar.all', async () => {
    host.http_route('/events', { headers: { 'X-Poll-Interval': '60' }, body: '1' });
    const before = host.http_hits().length;
    /** @returns {Generator<Promise<unknown>, unknown, unknown>} */
    function* get() {
        return yield http.get(`${base}/events`);
    }
    const p = poll(
        '20ms',
        /** @returns {Generator<Promise<unknown>, unknown, unknown>} */
        function* () {
            // A generator, so `all` runs it under a child owner of the run's.
            return yield all([get()]);
        },
    );
    const stop = effect(() => p.get());
    await settle();
    await wait(100);
    stop();
    assert_eq(host.http_hits().length - before, 1, 'one run in 100 ms');
});

await run();
