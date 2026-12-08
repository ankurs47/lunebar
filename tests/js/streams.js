// Streams (api.md, "Processes, sockets and files"): bar.process and bar.socket, lines read and split
// by the host.
import { callback, host } from 'lunebar:/lunebar/host.js';
import { backoff } from 'lunebar:/lunebar/streams.js';
import { process, socket, spawn } from 'lunebar';
import { assert_eq, run, test, wait } from './harness.js';

/**
 * Resolves once `done()` holds, polling the main loop; rejects after `ms`.
 *
 * @param {() => boolean} done
 * @param {number} [ms]
 */
async function until(done, ms = 2000) {
    const deadline = Date.now() + ms;
    while (!done()) {
        if (Date.now() > deadline) throw new Error('timed out');
        await wait(5);
    }
}

test('process: lines in order, then the exit status', async () => {
    /** @type {string[]} */
    const lines = [];
    let status = -1;
    process(['sh', '-c', 'printf "a\\nb\\r\\n"; printf "c"; exit 3'], {
        on_line: (line) => lines.push(line),
        on_exit: (s) => {
            status = s;
        },
    });
    await until(() => status !== -1);
    assert_eq(lines, ['a', 'b', 'c']);
    assert_eq(status, 3);
});

test('process: env, json framing, writes to stdin and running', async () => {
    /** @type {unknown[]} */
    const got = [];
    const p = process(['sh', '-c', 'echo "{\\"v\\": \\"$V\\"}"; cat'], {
        env: { V: 'set' },
        framing: 'json',
        on_line: (msg) => got.push(msg),
    });
    await until(() => got.length === 1);
    assert_eq(p.running.peek(), true);
    p.write('{"echoed": 1}\n');
    await until(() => got.length === 2);
    assert_eq(got, [{ v: 'set' }, { echoed: 1 }]);
    p.kill();
    assert_eq(p.running.peek(), false);
});

test('process: killed with its owner', async () => {
    let pid = 0;
    const p = process(['sh', '-c', 'echo $$; exec sleep 30'], {
        on_line: (line) => {
            pid = Number(line);
        },
    });
    await until(() => pid > 0);
    p.kill();
    await until(() => !host.path_exists(`/proc/${pid}`));
});

test('process: restart starts it again with backoff', async () => {
    let starts = 0;
    process(['sh', '-c', 'echo started'], { restart: true, on_line: () => starts++ });
    await until(() => starts === 2, 3000);
});

test('process and spawn take a command of strings, framing lines or json', () => {
    /** @param {() => unknown} fn */
    const message = (fn) => {
        try {
            fn();
        } catch (e) {
            return /** @type {Error} */ (e).message;
        }
        return null;
    };
    assert_eq(
        message(() => process(/** @type {any} */ (['echo', 1]))),
        "process: expected a command like ['foot'], got an array",
    );
    assert_eq(
        message(() => spawn(/** @type {any} */ ('foot'))),
        `bar.spawn: expected a command like ['foot'], got the string "foot"`,
    );
    assert_eq(
        message(() => process(['true'], /** @type {any} */ ({ framing: 'csv' }))),
        `process: framing: expected one of 'lines', 'json', got the string "csv"`,
    );
});

test('backoff doubles up to a cap', () => {
    assert_eq([0, 1, 2, 10].map(backoff), [0.5, 1, 2, 30]);
});

/** A Unix socket server (a test host function) that records what it's sent and can send to its client. */
class Server {
    /** @type {string[]} */
    received = [];

    constructor() {
        this.path = `${host.temp_dir()}/s.sock`;
        this.id = host.serve(
            this.path,
            callback((_, line) => this.received.push(line)),
        );
    }

    /** @param {string} text */
    send(text) {
        host.server_send(this.id, text);
    }

    drop() {
        host.server_drop(this.id);
    }

    stop() {
        host.free(this.id);
    }
}

test('socket: messages split across writes, send, and reconnecting', async () => {
    const server = new Server();
    /** @type {unknown[]} */
    const got = [];
    let opened = 0;
    let closed = 0;
    const s = socket(server.path, {
        framing: 'json',
        on_open: (sock) => {
            opened++;
            sock.send({ hello: opened });
        },
        on_message: (msg) => got.push(msg),
        on_close: () => closed++,
    });
    await until(() => server.received.length === 1);
    assert_eq(s.connected.peek(), true);
    assert_eq(server.received, ['{"hello":1}']);
    server.send('{"a":');
    await wait(20);
    server.send('1}\n{"b":2}\n');
    await until(() => got.length === 2);
    assert_eq(got, [{ a: 1 }, { b: 2 }]);
    server.drop();
    await until(() => closed === 1);
    assert_eq(s.connected.peek(), false);
    await until(() => server.received.length === 2, 3000);
    assert_eq(server.received[1], '{"hello":2}', 'reconnected');
    s.close();
    server.stop();
});

test('socket: send while disconnected throws', async () => {
    const s = socket('/nonexistent/lunebar.sock');
    try {
        s.send('x');
    } catch (e) {
        assert_eq(
            /** @type {Error} */ (e).message,
            'socket /nonexistent/lunebar.sock: not connected',
        );
        s.close();
        return;
    }
    throw new Error('expected a throw');
});

await run();
