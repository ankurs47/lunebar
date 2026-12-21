// svc.system (services.md) over a fake reading: memory and swap as live records whose keys wake
// only their own readers, each feed followed while its fields are read, and the lists' items.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, reading, run, settle, test } from '../harness.js';

const READING = {
    cpu: 23,
    cpu_history: [20, 23],
    cpu_model: 'AMD Ryzen 7 3700X',
    threads: 2,
    memory: { total: 1000, available: 640, cached: 200, swap_total: 0, swap_free: 0 },
    load: [1.5, 1.25, 1],
    uptime: 60,
    cores: [
        { id: 'cpu0', usage: 10, frequency: 3.6e9 },
        { id: 'cpu1', usage: 30, frequency: null },
    ],
    disks: [
        { mount: '/', device: '/dev/nvme0n1p3', fs: 'btrfs', total: 100, used: 50, available: 50 },
    ],
    processes: [{ pid: 42, name: 'firefox', cpu: 18.4, memory: 62 }],
};

host.fake_service('system', READING);
const { svc } = await import('lunebar');
host.service_configure('system', { linger: 0 });

test('each feed runs while its fields are read', async () => {
    assert_eq(host.service_following('system'), {
        totals: false,
        details: false,
        processes: false,
    });
    /** @type {unknown[]} */
    let seen = [];
    const stop = reading(() => {
        seen = [
            svc.system.cpu.get(),
            svc.system.memory.percent.get(),
            svc.system.swap.percent.get(),
        ];
    });
    await settle();
    assert_eq(host.service_following('system'), { totals: true, details: false, processes: false });
    assert_eq(seen, [23, 36, null]);
    stop();
    await settle();
    assert_eq(host.service_following('system').totals, false);
});

test('a record key wakes only its readers', async () => {
    let runs = 0;
    /** @type {unknown} */
    let used = null;
    const stop = reading(() => {
        svc.system.memory.total.get();
        runs++;
    });
    const stop_used = reading(() => {
        used = svc.system.memory.used.get();
    });
    await settle();
    const before = runs;
    host.fake_service('system', { ...READING, memory: { ...READING.memory, available: 500 } });
    await settle();
    assert_eq([runs - before, used], [0, 500]);
    stop();
    stop_used();
    await settle();
});

test('cores, disks and processes are live items', async () => {
    /** @type {unknown[]} */
    let seen = [];
    const stop = reading(() => {
        const [core] = svc.system.cores.get();
        const [disk] = svc.system.disks.get();
        const [top] = svc.system.processes.get();
        seen = [core?.id, core?.frequency.get(), disk?.id, disk?.percent.get(), top?.name.get()];
    });
    await settle();
    assert_eq(host.service_following('system'), { totals: false, details: true, processes: true });
    assert_eq(seen, ['cpu0', 3.6e9, '/', 50, 'firefox']);
    stop();
    await settle();
});

await run();
