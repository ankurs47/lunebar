// svc.sensors (services.md) over fake readings: followed while read, the CPU's temperature picked
// from the known drivers, and readings as live items.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, reading, run, settle, test } from '../harness.js';

/** @param {string} id @param {string} label @param {number} value */
const temperature = (id, label, value) => ({
    id,
    chip: id.split('/')[0],
    label,
    kind: 'temperature',
    value,
    high: null,
    critical: 100,
});

host.fake_service('sensors', {
    readings: [
        temperature('asusec/temp2', 'CPU', 43),
        { id: 'asusec/fan1', chip: 'asusec', label: 'CPU_Opt', kind: 'fan', value: 1148 },
        temperature('k10temp/temp1', 'Tctl', 52),
    ],
});
const { svc } = await import('lunebar');
host.service_configure('sensors', { linger: 0 });

test('followed while read, with the CPU from k10temp', async () => {
    assert_eq(host.service_following('sensors'), false);
    /** @type {unknown[]} */
    let seen = [];
    const stop = reading(() => {
        seen = [
            svc.sensors.available.get(),
            svc.sensors.temperature.get(),
            svc.sensors.cpu.get()?.id,
        ];
    });
    await settle();
    assert_eq(host.service_following('sensors'), true);
    assert_eq(seen, [true, 52, 'k10temp/temp1']);
    stop();
    await settle();
    assert_eq(host.service_following('sensors'), false);
});

test('readings are live items with their kind and limits', async () => {
    /** @type {unknown[]} */
    let seen = [];
    const stop = reading(() => {
        seen = svc.sensors.readings.get().map((r) => [r.id, r.kind.get(), r.critical.get()]);
    });
    await settle();
    assert_eq(seen, [
        ['asusec/temp2', 'temperature', 100],
        ['asusec/fan1', 'fan', null],
        ['k10temp/temp1', 'temperature', 100],
    ]);
    stop();
    await settle();
});

await run();
