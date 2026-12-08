// bar.ipc.on (ipc.md, "Custom commands"): `lunebar msg call` runs the handler with the arguments
// and replies with what it returns; host.ipc_call stands in for the socket.
import { serve_commands } from 'lunebar:/lunebar/commands.js';
import { dropdowns } from 'lunebar:/lunebar/dropdowns.js';
import { call, callback_count, host, subscribe } from 'lunebar:/lunebar/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/owner.js';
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

test('a refused handler leaves no callback', () => {
    ipc.on('theme', () => 'a');
    const callbacks = callback_count();
    thrown(() => ipc.on('theme', () => 'b'));
    assert_eq(callback_count(), callbacks);
});

test('a subscription stopped early frees its handle once', () => {
    const owner = new Owner(current_owner());
    const callbacks = callback_count();
    const off = subscribe(
        owner,
        (id) => host.ipc_on('early', id),
        () => {},
    );
    off();
    assert_eq(host.ipc_names(), [], 'freed by off');
    assert_eq(callback_count(), callbacks, 'callback forgotten');
    owner.dispose();
});

test('a subscription frees its handle once, however often it is stopped', () => {
    const free = host.free;
    let frees = 0;
    host.free = (/** @type {number} */ handle) => {
        frees++;
        free(handle);
    };
    try {
        const owner = new Owner(current_owner());
        const off = subscribe(
            owner,
            (id) => host.ipc_on('twice', id),
            () => {},
        );
        off();
        off();
        owner.dispose();
        const other = new Owner(current_owner());
        const later = subscribe(
            other,
            (id) => host.ipc_on('later', id),
            () => {},
        );
        other.dispose();
        later();
        assert_eq(frees, 2);
    } finally {
        host.free = free;
    }
});

test('a handler goes with its owner', () => {
    assert_eq(host.ipc_names(), [], 'the earlier tests freed theirs');
    assert_eq(host.handle_counts().ipc, undefined);
});

/**
 * The reply to `lunebar msg <command> [name] [--output <o>]`: `{ ok }` or `{ error }`.
 *
 * @param {string} command
 * @param {string | null} name
 * @param {{ output?: string }} [options]
 */
function msg(command, name, options = {}) {
    return call('ipc_run', command, [name, options]).then(
        (ok) => ({ ok }),
        (e) => ({ error: e.message }),
    );
}

/**
 * A dropdown's anchor in the bar's registry, recording whether it's open.
 *
 * @param {string} name
 * @param {string} output
 */
function anchor(name, output) {
    const a = {
        name,
        output,
        bar: 'main',
        is_open: false,
        open() {
            a.is_open = true;
            dropdowns.opened(a);
        },
        close() {
            a.is_open = false;
            dropdowns.closed(a);
        },
    };
    return { a, remove: dropdowns.add(a) };
}

test('open, close and toggle reach the dropdowns by name and output', async () => {
    const owner = new Owner(null);
    serve_commands(owner);
    const clock = anchor('clock', 'DP-1');
    const copy = anchor('clock', 'HDMI-A-1');
    assert_eq(await msg('open', 'clock'), { ok: null });
    assert_eq([clock.a.is_open, copy.a.is_open], [true, false], 'the first bar without a focus');
    assert_eq(await msg('toggle', 'clock', { output: 'HDMI-A-1' }), { ok: null });
    assert_eq([clock.a.is_open, copy.a.is_open], [false, true]);
    assert_eq(await msg('close', null), { ok: null });
    assert_eq(copy.a.is_open, false, 'close with no name closes the open one');
    assert_eq(await msg('toggle', 'clok'), {
        error: "no dropdown named 'clok' (did you mean 'clock'?); dropdowns: clock",
    });
    assert_eq(await msg('open', 'clock', { output: 'eDP-1' }), {
        error: "no dropdown named 'clock' on output 'eDP-1'; it's on DP-1, HDMI-A-1",
    });
    clock.remove();
    copy.remove();
    owner.dispose();
    assert_eq(host.handle_counts().ipc, undefined, 'the commands go with their owner');
    assert_eq(await msg('open', 'clock'), {
        error: "'open' has no answer in this config's runtime",
    });
});

await run();
