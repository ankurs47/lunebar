// bar.ipc.on (ipc.md, "Custom commands"): `lunebar msg call` runs the handler with the arguments
// and replies with what it returns; host.ipc_call stands in for the socket.
import { call, host } from 'lunebar:/lunebar/host.js';
import { ipc, sleep } from 'lunebar';
import { assert_eq, run, test } from './harness.js';

/**
 * The reply to `lunebar msg call name ...args`: `{ ok }` or `{ error }`.
 *
 * @param {string} name
 * @param {unknown[]} args
 */
function msg_call(name, ...args) {
    return call('ipc_call', name, args).then(
        (ok) => ({ ok }),
        (e) => ({ error: e.message }),
    );
}

/** @param {() => unknown} fn */
function thrown(fn) {
    try {
        fn();
    } catch (e) {
        return e instanceof Error ? e.message : String(e);
    }
    return null;
}

test('the handler gets the arguments and its return value is the reply', async () => {
    // Registered before the first await, which loses the test's owner.
    ipc.on('join', (...parts) => parts.join('+'));
    ipc.on('nothing', () => {});
    ipc.on('data', () => ({ n: 1, list: [true] }));
    assert_eq(await msg_call('join', 'a', 'b'), { ok: 'a+b' });
    assert_eq(await msg_call('nothing'), { ok: null });
    assert_eq(await msg_call('data'), { ok: { n: 1, list: [true] } });
});

test('async and generator handlers are awaited', async () => {
    ipc.on('later', async (x) => {
        await sleep('10ms');
        return `later ${x}`;
    });
    ipc.on('gen', function* () {
        yield sleep('10ms');
        return 'done';
    });
    assert_eq(await msg_call('later', '1'), { ok: 'later 1' });
    assert_eq(await msg_call('gen'), { ok: 'done' });
});

test('a throw or rejection is the error', async () => {
    ipc.on('boom', () => {
        throw new Error('no vpn');
    });
    ipc.on('reject', () => Promise.reject(new Error('timed out')));
    assert_eq(await msg_call('boom'), { error: 'no vpn' });
    assert_eq(await msg_call('reject'), { error: 'timed out' });
});

test('one handler per name, names are snake_case, unknown names list the known', async () => {
    ipc.on('theme', () => 'a');
    assert_eq(
        thrown(() => ipc.on('theme', () => 'b')),
        "bar.ipc.on: 'theme' already has a handler",
    );
    assert_eq(
        thrown(() => ipc.on('Theme-2', () => 'b')),
        "bar.ipc.on: 'Theme-2' isn't a name: use letters, digits and _ (snake_case)",
    );
    assert_eq(await msg_call('them'), { error: "no handler named 'them'; handlers: theme" });
});

test('a handler goes with its owner', () => {
    assert_eq(host.ipc_names(), [], 'the earlier tests freed theirs');
    assert_eq(host.handle_counts().ipc, undefined);
});

await run();
