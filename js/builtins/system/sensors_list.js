// The system dropdown's sensors (builtins.md, "The system dropdown"; `bar.dropdowns.sensors`): a
// row per chip, folded, with its hottest temperature; unfolded, each temperature with a `critical`
// is a bar against it and the other readings are facts. `readings` lists ids to show instead,
// one row each. Hidden without any reading.
import { format, icon, state, w } from '../../lunebar/api.js';
import { service_of } from '../source.js';

/**
 * @typedef {import('../../lunebar/services/svc.js').SensorsService} SensorsService
 * @typedef {import('../../lunebar/services/svc.js').SensorReading} SensorReading
 *
 * @typedef {object} SensorsOptions
 * @property {SensorsService} [source] a service in place of `svc.sensors`
 * @property {string[]} [readings] these readings' ids, in this order, in place of a row per chip
 */

/** Chips by driver: what a person calls them, and their icon. */
const CHIPS = [
    { drivers: ['k10temp', 'zenpower', 'coretemp', 'cpu_thermal'], name: 'CPU', icon: 'cpu' },
    { drivers: ['amdgpu', 'nouveau', 'radeon', 'i915', 'xe'], name: 'GPU', icon: 'tv' },
    { drivers: ['nvme', 'drivetemp'], name: 'Drive', icon: 'disk' },
    { drivers: ['iwlwifi', 'mt7921', 'ath11k', 'ath12k'], name: 'Wi-Fi', icon: 'wifi_strength_4' },
    {
        drivers: ['asusec', 'asus_ec_sensors', 'nct6775', 'nct6683', 'it87'],
        name: 'Motherboard',
        icon: 'devices',
    },
    { drivers: ['acpitz'], name: 'ACPI', icon: 'temperature' },
];

/**
 * The section.
 *
 * @param {SensorsOptions} [options]
 */
export function sensors_list({ source, readings } = {}) {
    const t = /** @type {SensorsService} */ (service_of(source, 'sensors'));
    const rows = readings
        ? w.each(() => picked(t, readings), reading_row)
        : // A string item reaches its row as it is, its own key.
          w.each(
              () => chip_ids(t.readings.get()),
              (/** @type {string} */ id) => chip_row(t, id),
          );
    return w.section('Sensors', [rows], { class: 'sensors', visible: t.available });
}

/**
 * The readings named, in the order named.
 *
 * @param {SensorsService} t
 * @param {string[]} ids
 */
function picked(t, ids) {
    const all = t.readings.get();
    return ids.flatMap((id) => all.filter((r) => r.id === id));
}

/**
 * Each chip's id (`k10temp`, `nvme@nvme1`) once, in the readings' order.
 *
 * @param {SensorReading[]} readings
 */
export function chip_ids(readings) {
    return [...new Set(readings.map((r) => chip_of(r.id)))];
}

/** @param {string} id a reading's id, `<chip>/<input>`; a source's own may have no `/` */
const chip_of = (id) => (id.includes('/') ? id.slice(0, id.lastIndexOf('/')) : id);

/**
 * A chip's row: folded to its name and hottest temperature, unfolded to its readings.
 *
 * @param {SensorsService} t
 * @param {string} id
 */
function chip_row(t, id) {
    const readings = () => t.readings.get().filter((r) => chip_of(r.id) === id);
    const driver = () => readings()[0]?.chip.get() ?? id;
    const open = state(false);
    return w.item({
        icon: () => icon[known(driver())?.icon ?? 'temperature'],
        title: () => known(driver())?.name ?? driver(),
        subtitle: () => (known(driver()) ? id : null),
        trailing: [
            w.label(() => hottest(readings()), { class: 'detail' }),
            w.icon(() => (open.get() ? icon.chevron_down : icon.chevron_right)),
        ],
        expanded: open,
        on_click: () => open.set(!open.peek()),
        body: chip_body(readings),
    });
}

/**
 * The chip driver's entry in CHIPS: Wi-Fi's `iwlwifi_1` by its prefix.
 *
 * @param {string} driver
 */
export function known(driver) {
    return CHIPS.find((c) => c.drivers.some((d) => driver === d || driver.startsWith(`${d}_`)));
}

/**
 * The highest temperature, or nothing for a chip without one.
 *
 * @param {SensorReading[]} readings
 */
function hottest(readings) {
    const temperatures = readings.filter((r) => r.kind.get() === 'temperature');
    if (temperatures.length === 0) return '';
    return format.celsius(Math.max(...temperatures.map((r) => r.value.get())));
}

/**
 * Temperatures with a `critical` as bars against it, then the rest as facts.
 *
 * @param {() => SensorReading[]} readings
 */
function chip_body(readings) {
    const barred = (/** @type {SensorReading} */ r) =>
        r.kind.get() === 'temperature' && r.critical.get() !== null;
    return w.column(
        [
            w.each(() => readings().filter(barred), reading_bar),
            w.facts(() =>
                readings()
                    .filter((r) => !barred(r))
                    .map((r) => [r.label.get(), reading_text(r)]),
            ),
        ],
        { gap: 'xs', class: 'readings' },
    );
}

/**
 * A temperature as a bar against its `critical`.
 *
 * @param {SensorReading} r
 */
function reading_bar(r) {
    return w.ranked(r.label, r.value, {
        max: () => r.critical.get() ?? 100,
        format: (/** @type {number} */ n) => format.celsius(n),
    });
}

/**
 * One reading named by `readings`, by its label: a bar where it has a `critical`.
 *
 * @param {SensorReading} r
 */
function reading_row(r) {
    if (r.kind.get() === 'temperature' && r.critical.get() !== null) return reading_bar(r);
    return w.facts(() => [[r.label.get(), reading_text(r)]]);
}

/**
 * A reading in its unit: `52°C`, `1148 rpm`, `1.14 V`, `8.0 A`, `13 W of 170 W`.
 *
 * @param {SensorReading} r
 */
export function reading_text(r) {
    const v = r.value.get();
    const high = r.high.get();
    switch (r.kind.get()) {
        case 'temperature':
            return format.celsius(v);
        case 'fan':
            return v === 0 ? 'stopped' : `${Math.round(v)} rpm`;
        case 'voltage':
            return `${v.toFixed(2)} V`;
        case 'current':
            return `${v.toFixed(1)} A`;
        default:
            return high !== null
                ? `${Math.round(v)} W of ${Math.round(high)} W`
                : `${Math.round(v)} W`;
    }
}
