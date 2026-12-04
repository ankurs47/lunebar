// The spike's checks. Probes report what the engine does without failing the run.
import {
    button,
    current,
    every,
    label,
    live,
    Owner,
    run_blocking,
    signal,
    sleep,
    swap_owner,
    task,
} from './host.js';

const host = globalThis.__host;
let failures = 0;

function assert(ok, what) {
    if (!ok) throw new Error(what);
}

async function check(name, fn, { probe = false } = {}) {
    try {
        const note = await fn();
        console.log(`PASS  ${name}${note ? ` (${note})` : ''}`);
    } catch (e) {
        if (probe) {
            console.log(`PROBE ${name}: ${e.message}`);
        } else {
            failures++;
            console.log(`FAIL  ${name}: ${e.message}\n${e.stack ?? ''}`);
        }
    }
}

const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);

await check('a signal drives a label', () => {
    const owner = new Owner(null);
    const s = signal('a');
    const l = owner.run(() => label(() => s()));
    s('b');
    assert(host.text(l.id) === 'b', `label says ${host.text(l.id)}`);
    owner.dispose();
});

await check('a click runs its handler before emit_clicked returns', () => {
    const owner = new Owner(null);
    let clicks = 0;
    const b = owner.run(() => button('x', { on_clicked: () => clicks++ }));
    host.emit_clicked(b.id);
    assert(clicks === 1, `clicks = ${clicks}`);
    owner.dispose();
});

await check('disposing an owner frees every handle and closure', async () => {
    const before = live();
    const owner = new Owner(null);
    let ref;
    owner.run(() => {
        const captured = { big: new Array(1000).fill(1) };
        ref = new WeakRef(captured);
        button('x', { on_clicked: () => captured.big.length });
        label(() => 'y');
        every(1000, () => captured.big.length);
    });
    assert(!same(live(), before), 'nothing was made');
    owner.dispose();
    assert(same(live(), before), `before ${JSON.stringify(before)}, after ${JSON.stringify(live())}`);
    await sleep(0);
    host.gc();
    assert(ref.deref() === undefined, 'the closure is still alive');
});

await check('blocking work runs off the main thread and resolves', async () => {
    const worker = await run_blocking('thread');
    assert(worker !== host.thread_id(), `ran on the main thread ${worker}`);
    const stat = await run_blocking('read', '/proc/self/stat');
    assert(stat.length > 0, 'empty read');
    return `main ${host.thread_id()}, worker ${worker}`;
});

await check('blocking errors reject', async () => {
    let error;
    try {
        await run_blocking('read', '/nonexistent');
    } catch (e) {
        error = e;
    }
    assert(error?.message.includes('/nonexistent'), `got ${error}`);
});

await check('the main loop runs during blocking work', async () => {
    const order = [];
    const slow = run_blocking('sleep', 200).then(() => order.push('worker'));
    await sleep(20);
    order.push('timer');
    await slow;
    assert(same(order, ['timer', 'worker']), order.join(','));
});

await check('a generator task keeps its owner across waits', async () => {
    const owner = new Owner(null);
    const seen = await task(owner, function* () {
        yield sleep(1);
        yield run_blocking('thread');
        return current;
    });
    assert(seen === owner, 'owner lost');
});

const hook_counts = { init: 0, before: 0, after: 0, resolve: 0 };
function install_owner_hook() {
    const owner_of = new WeakMap();
    const saved = [];
    globalThis.__promise_hook = (type, promise) => {
        hook_counts[type]++;
        if (type === 'init') owner_of.set(promise, current);
        else if (type === 'before') saved.push(swap_owner(owner_of.get(promise) ?? null));
        else if (type === 'after') swap_owner(saved.pop() ?? null);
    };
}
install_owner_hook();

await check(
    'promise hook: owner survives `await`',
    async () => {
        const owner = new Owner(null);
        const seen = await owner.run(async () => {
            await sleep(1);
            return current;
        });
        assert(seen === owner, `owner lost; hook calls ${JSON.stringify(hook_counts)}`);
    },
    { probe: true },
);

await check(
    'promise hook: owner survives `.then`',
    async () => {
        const owner = new Owner(null);
        const seen = await owner.run(() => sleep(1).then(() => current));
        assert(seen === owner, `owner lost; hook calls ${JSON.stringify(hook_counts)}`);
    },
    { probe: true },
);
delete globalThis.__promise_hook;

await check('cost: signal -> effect -> label.set_text', () => {
    const owner = new Owner(null);
    const s = signal(0);
    owner.run(() => label(() => s()));
    const n = 20000;
    for (let i = 0; i < 1000; i++) s(-i - 1);
    const t0 = host.monotonic_us();
    for (let i = 0; i < n; i++) s(i);
    const ns = ((host.monotonic_us() - t0) * 1000) / n;
    owner.dispose();
    return `${ns.toFixed(0)} ns per update`;
});

await check('cost: JS -> Rust host call', () => {
    const n = 200000;
    let x = 0;
    for (let i = 0; i < 10000; i++) x += host.noop(i);
    const t0 = host.monotonic_us();
    for (let i = 0; i < n; i++) x += host.noop(i);
    const ns = ((host.monotonic_us() - t0) * 1000) / n;
    return `${ns.toFixed(0)} ns per call`;
});

await check('memory', () => `PSS ${(host.pss_kb() / 1024).toFixed(1)} MB with ${host.bar_count()} bar(s)`);

console.log(failures ? `${failures} failed` : 'all passed');
host.exit(failures);
