// Streams (api.md, "Processes, sockets and files"): bar.process and bar.socket, lines read and split
// in Vala.
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';
import { backoff } from 'resource:///dev/lunebar/js/lunebar/streams.js';
import { process, socket } from 'lunebar';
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
    await until(() => !GLib.file_test(`/proc/${pid}`, GLib.FileTest.EXISTS));
});

test('process: restart starts it again with backoff', async () => {
    let starts = 0;
    process(['sh', '-c', 'echo started'], { restart: true, on_line: () => starts++ });
    await until(() => starts === 2, 3000);
});

test('backoff doubles up to a cap', () => {
    assert_eq([0, 1, 2, 10].map(backoff), [0.5, 1, 2, 30]);
});

/** A Unix socket server that records what it's sent and can send lines to its client. */
class Server {
    /** @type {string[]} */
    received = [];
    /** @type {Gio.SocketConnection | null} */
    client = null;
    accepted = 0;

    constructor() {
        this.path = `${GLib.dir_make_tmp('lunebar-socket-XXXXXX')}/s.sock`;
        this.service = new Gio.SocketService();
        this.service.add_address(
            Gio.UnixSocketAddress.new(this.path),
            Gio.SocketType.STREAM,
            Gio.SocketProtocol.DEFAULT,
            null,
        );
        this.service.connect('incoming', (_, connection) => {
            this.accepted++;
            this.client = connection;
            this.read(Gio.DataInputStream.new(connection.get_input_stream()));
            return true;
        });
        this.service.start();
    }

    /** @param {Gio.DataInputStream} input */
    read(input) {
        input.read_line_async(GLib.PRIORITY_DEFAULT, null, (_, result) => {
            try {
                const [line] = input.read_line_finish_utf8(result);
                if (line === null) return;
                this.received.push(line);
                this.read(input);
            } catch {
                // The connection closed.
            }
        });
    }

    /** @param {string} text */
    send(text) {
        this.client?.get_output_stream().write_all(new TextEncoder().encode(text), null);
    }

    drop() {
        this.client?.close(null);
        this.client = null;
    }

    stop() {
        this.drop();
        this.service.stop();
        this.service.close();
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
