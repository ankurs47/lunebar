// w.system (builtins.md) over fake readings: its meters, their tones from the levels and the CPU
// sensor's own, the graph from either history, the config's warning, and the tooltip.
// Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/host.js';
import { assert_eq, needs_display, run, settle, test, thrown } from './harness.js';

needs_display();

const GIB = 2 ** 30;

/** @param {Record<string, unknown>} [changes] */
const system = (changes = {}) =>
    host.fake_system({
        cpu: 23,
        cpu_history: [20, 23],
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
    host.fake_sensors({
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
const { state, w } = await import('lunebar');
host.service_configure('sensors', { linger: 0 });
const { assert_frees, has, on_bar, texts, with_class } = await import('./tree.js');

test('CPU and memory by default; temperature when shown', async () => {
    const widget = on_bar(w.system());
    await settle();
    assert_eq([widget().visible, texts(widget())], [true, ['23%', '25%']]);
    await settle();
    // First in the file: bars built by `on_bar` stay up, and a later one shows the temperature.
    assert_eq(host.sensors_following(), false, 'no temperature shown, no hwmon reads');
    const all = on_bar(w.system({ show: ['temperature', 'cpu'] }));
    await settle();
    assert_eq(texts(all()), ['52°C', '23%']);
});

test('levels tone each meter; the sensor’s own critical, else 80 and 90', async () => {
    system({ cpu: 96 });
    sensors(null, 85);
    const widget = on_bar(w.system({ show: ['cpu', 'memory', 'temperature'] }));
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
    const graph = (/** @type {import('./tree.js').Tree} */ t) => with_class(t, 'cpu-graph').length;
    const plain = on_bar(w.system());
    const drawn = on_bar(w.system({ graph: true }));
    const prometheus = state([10, 40, 70]);
    const other = on_bar(w.system({ graph: true, history: { values: prometheus, seconds: 3600 } }));
    await settle();
    assert_eq([graph(plain()), graph(drawn()), graph(other())], [0, 1, 1]);
    assert_eq(
        thrown(() => w.system({ history: [1, 2] })).message.includes('{ values, seconds }'),
        true,
    );
});

test('a warning adds a danger icon and leads the tooltip', async () => {
    const warning = state(/** @type {string | null} */ (null));
    const widget = on_bar(w.system({ warning }));
    await settle();
    const tooltip = 'CPU 23% · load 1.50\nMemory 4.0 GiB of 16 GiB';
    assert_eq([has(widget(), 'warned'), widget().tooltip], [false, tooltip]);
    warning.set('CPU_Opt fan stopped');
    await settle();
    assert_eq(has(widget(), 'warned'), true);
    const [alert] = with_class(widget(), 'alert');
    assert_eq([has(alert, 'tone-danger'), has(alert, 'warning')], [true, false]);
    assert_eq(String(widget().tooltip).split('\n')[0], 'CPU_Opt fan stopped');
    const hot = on_bar(w.system({ show: ['temperature'] }));
    await settle();
    assert_eq(String(hot().tooltip).split('\n').at(-1), 'CPU temperature 52°C');
});

test('hidden while /proc can’t be read', async () => {
    system({ available: false });
    const widget = on_bar(w.system());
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
    await assert_frees(() => w.system({ graph: true, show: ['cpu', 'memory', 'temperature'] }));
});

await run();
