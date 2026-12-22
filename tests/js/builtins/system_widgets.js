// w.system and its dropdown (builtins.md) over fake readings: the meters, their tones from the
// levels and the CPU sensor's own, the graph, the warning, the tooltip; the dropdown's sections.
// Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, needs_display, run, settle, test, thrown } from '../harness.js';

needs_display();

const GIB = 2 ** 30;

/** @param {Record<string, unknown>} [changes] */
const system = (changes = {}) =>
    host.fake_service('system', {
        cpu: 23,
        cpu_history: [20, 23],
        cpu_model: 'AMD Ryzen 7 3700X',
        threads: 2,
        memory: {
            total: 16 * GIB,
            available: 12 * GIB,
            cached: GIB,
            swap_total: 0,
            swap_free: 0,
        },
        load: [1.5, 1.25, 1],
        uptime: 60,
        ...changes,
    });

/** @param {number | null} critical @param {number} [value] */
const sensors = (critical, value = 52) =>
    host.fake_service('sensors', {
        readings: [
            {
                id: 'k10temp/temp1',
                chip: 'k10temp',
                label: 'Tctl',
                kind: 'temperature',
                value,
                critical,
            },
        ],
    });

system();
sensors(null);
const { dropdowns, state, w } = await import('lunebar');
host.service_configure('sensors', { linger: 0 });
const { assert_frees, has, on_bar, opened, texts, with_class } = await import('../tree.js');

let widgets = 0;
/**
 * `w.system`, named apart: `on_bar`'s bars stay up, and a bar takes one dropdown per name.
 *
 * @param {Parameters<typeof w.system>[0]} [options]
 */
const named = (options = {}) => w.system({ name: `system-${widgets++}`, ...options });

test('CPU and memory by default; temperature when shown', async () => {
    const widget = on_bar(named());
    await settle();
    assert_eq([widget().visible, texts(widget())], [true, ['23%', '25%']]);
    await settle();
    // First in the file: bars built by `on_bar` stay up, and a later one shows the temperature.
    assert_eq(host.service_following('sensors'), false, 'no temperature shown, no hwmon reads');
    const all = on_bar(named({ show: ['temperature', 'cpu'] }));
    await settle();
    assert_eq(texts(all()), ['52°C', '23%']);
});

test('levels tone each meter; the sensor’s own critical, else 80 and 90', async () => {
    system({ cpu: 96 });
    sensors(null, 85);
    const widget = on_bar(named({ show: ['cpu', 'memory', 'temperature'] }));
    await settle();
    const tone = (/** @type {string} */ stat) => {
        const [meter] = with_class(widget(), stat);
        if (has(meter, 'tone-danger')) return 'danger';
        return has(meter, 'tone-warning') ? 'warning' : null;
    };
    assert_eq([tone('cpu'), tone('memory'), tone('temperature')], ['danger', null, 'warning']);
    sensors(84, 85);
    await settle();
    assert_eq(tone('temperature'), 'danger', 'past its critical');
    const own = on_bar(
        w.system({ show: ['temperature'], levels: { temperature: { warning: 90 } } }),
    );
    await settle();
    assert_eq(has(with_class(own(), 'temperature')[0], 'tone-danger'), false);
    system();
    sensors(null);
    await settle();
});

test('the graph draws the service’s history, or the option’s', async () => {
    const graph = (/** @type {import('../tree.js').Tree} */ t) => with_class(t, 'cpu-graph').length;
    const plain = on_bar(named());
    const drawn = on_bar(named({ graph: true }));
    const prometheus = state([10, 40, 70]);
    const other = on_bar(named({ graph: true, history: { values: prometheus, seconds: 3600 } }));
    await settle();
    assert_eq([graph(plain()), graph(drawn()), graph(other())], [0, 1, 1]);
    assert_eq(
        thrown(() => w.system({ history: [1, 2] })).message.includes('{ values, seconds }'),
        true,
    );
});

test('a warning adds a danger icon and leads the tooltip', async () => {
    const warning = state(/** @type {string | null} */ (null));
    const widget = on_bar(named({ warning }));
    await settle();
    const tooltip = [
        'AMD Ryzen 7 3700X',
        'CPU 23% · 2 threads · load 1.50 1.25 1.00',
        'Memory 25% · 4.0 GiB of 16 GiB · cache 1.0 GiB',
        'Up 1m',
        'Click to see CPU, memory, sensors, disks and processes',
    ].join('\n');
    assert_eq([has(widget(), 'warned'), widget().tooltip], [false, tooltip]);
    const [meter] = with_class(widget(), 'cpu');
    assert_eq(meter.tooltip, tooltip, 'a meter has the whole summary, not its bare value');
    warning.set('CPU_Opt fan stopped');
    await settle();
    assert_eq(has(widget(), 'warned'), true);
    const [alert] = with_class(widget(), 'alert');
    assert_eq([has(alert, 'tone-danger'), has(alert, 'warning')], [true, false]);
    assert_eq(String(widget().tooltip).split('\n')[0], 'CPU_Opt fan stopped');
    const hot = on_bar(named({ show: ['temperature'] }));
    await settle();
    assert_eq(String(hot().tooltip).split('\n').at(-3), 'Temperature 52°C');
});

test('hidden while /proc can’t be read', async () => {
    system({ available: false });
    const widget = on_bar(named());
    await settle();
    assert_eq(widget().visible, false);
    system();
    await settle();
});

test('options are checked', () => {
    // @ts-expect-error: no such stat, which is the point
    assert_eq(thrown(() => w.system({ show: ['gpu'] })) !== null, true);
    assert_eq(thrown(() => w.system({ levels: { cpu: { high: 1 } } })) !== null, true);
    assert_eq(thrown(() => w.system({ format: { disk: () => '' } })) !== null, true);
    assert_eq(thrown(() => w.system({ levels: [] })) !== null, true);
});

test('freed with its owner', async () => {
    await assert_frees(() => named({ graph: true, show: ['cpu', 'memory', 'temperature'] }));
});

const DETAILS = {
    cpu_frequency: 3.6e9,
    cores: [
        { id: 'cpu0', usage: 10, frequency: 3.6e9 },
        { id: 'cpu1', usage: 30, frequency: 3.6e9 },
    ],
    disks: [
        {
            mount: '/',
            device: '/dev/nvme0n1p3',
            fs: 'btrfs',
            total: 100 * GIB,
            used: 50 * GIB,
            available: 50 * GIB,
        },
    ],
    processes: [{ pid: 42, name: 'firefox', cpu: 18.4, memory: 2 * GIB }],
};

const CHIPS = {
    readings: [
        {
            id: 'amdgpu/temp1',
            chip: 'amdgpu',
            label: 'edge',
            kind: 'temperature',
            value: 38,
            critical: 100,
        },
        { id: 'amdgpu/fan1', chip: 'amdgpu', label: 'fan1', kind: 'fan', value: 0 },
        { id: 'amdgpu/power1', chip: 'amdgpu', label: 'PPT', kind: 'power', value: 13, high: 170 },
        { id: 'k10temp/temp1', chip: 'k10temp', label: 'Tctl', kind: 'temperature', value: 52 },
    ],
};

test('the dropdown: host, CPU, memory, disks and processes, read only while open', async () => {
    system(DETAILS);
    host.service_configure('system', { linger: 0 });
    await settle();
    const open = opened(() => dropdowns.system());
    await settle();
    const all = texts(open.tree());
    for (const text of ['AMD Ryzen 7 3700X', 'up 1m', '2 threads · 3.60 GHz', 'Last 2 min']) {
        assert_eq(all.includes(text), true, text);
    }
    assert_eq(all.includes('4.0 GiB of 16 GiB · cache 1.0 GiB'), true, 'memory as one block');
    assert_eq([all.includes('/'), all.includes('50 GiB of 100 GiB')], [true, true]);
    assert_eq(
        [all.includes('firefox'), all.includes('18.4%'), all.includes('2.0 GiB')],
        [true, true, true],
    );
    assert_eq(host.service_following('system'), { totals: true, details: true, processes: true });
    open.dispose();
    await settle();
    // `totals` stays: the bars built above are still up.
    const { details, processes } = host.service_following('system');
    assert_eq([details, processes], [false, false]);
    system();
});

test('sensors: a folded row per chip, its hottest; unfolded, bars against critical', async () => {
    host.fake_service('sensors', CHIPS);
    await settle();
    const open = opened(() => dropdowns.sensors());
    await settle();
    const rows = () => with_class(open.tree(), 'item');
    // A row's line: its body sits in a revealer, in the tree while folded.
    assert_eq(
        rows().map((r) => texts(r.children[0])),
        [
            ['GPU', 'amdgpu', '38°C'],
            ['CPU', 'k10temp', '52°C'],
        ],
    );
    assert_eq(has(rows()[0], 'expanded'), false);
    host.emit(/** @type {number} a widget JS made */ (rows()[0].children[0].id), 'clicked', null);
    await settle();
    const gpu = rows()[0];
    assert_eq(has(gpu, 'expanded'), true);
    assert_eq(
        with_class(gpu, 'ranked').map((r) => texts(r)),
        [['edge', '38°C']],
    );
    assert_eq(texts(with_class(gpu, 'facts')[0]), ['fan1', 'stopped', 'PPT', '13 W of 170 W']);
    open.dispose();
    sensors(null);
});

test('readings picks the rows; a history without seconds names no span', async () => {
    host.fake_service('sensors', CHIPS);
    await settle();
    const picked = opened(() => dropdowns.sensors({ readings: ['k10temp/temp1', 'amdgpu/temp1'] }));
    const prometheus = state([10, 20]);
    const own = opened(() => dropdowns.system({ history: { values: prometheus } }));
    const hour = opened(() => dropdowns.system({ history: { values: prometheus, seconds: 3600 } }));
    await settle();
    assert_eq(texts(picked.tree()), ['Sensors', 'Tctl', '52°C', 'edge', '38°C']);
    assert_eq(
        texts(own.tree()).some((t) => t.startsWith('Last')),
        false,
    );
    assert_eq(texts(hour.tree()).includes('Last 1 h'), true);
    for (const o of [picked, own, hour]) o.dispose();
    sensors(null);
});

test('the warning is a banner; the widget opens the dropdown', async () => {
    const open = opened(() => dropdowns.system({ warning: 'CPU_Opt fan stopped' }));
    await settle();
    const [banner] = with_class(open.tree(), 'message');
    assert_eq([texts(banner), has(banner, 'tone-danger')], [['CPU_Opt fan stopped'], true]);
    open.dispose();
    const widget = on_bar(named());
    await settle();
    assert_eq(has(widget(), 'clickable'), true);
    assert_eq(thrown(() => dropdowns.system({ readings: 'k10temp/temp1' })) !== null, true);
});

test('the dropdown is freed with its owner', async () => {
    system(DETAILS);
    host.fake_service('sensors', CHIPS);
    await settle();
    await assert_frees(() => dropdowns.system({ warning: 'w' }));
    system();
    sensors(null);
});

await run();
