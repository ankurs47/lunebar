// The system dropdown (builtins.md, "The system dropdown"; `bar.dropdowns.system`): the host's
// name over its CPU model, uptime as the header's chip, a config's warning as a banner, then CPU,
// memory, the sensors (a row per chip, folded), disks and the busiest processes, and a config's
// own sections last. Built per open, so the details and processes are read only while it's open.
import { format, hostname, icon, w } from '../../lunebar/api.js';
import { uptime_text } from '../power_menu.js';
import { service_of } from '../source.js';
import { sensors_list } from './sensors_list.js';
import { history_values, warning_text } from './shared.js';

/**
 * @typedef {import('../../lunebar/services/svc.js').SystemService} SystemService
 * @typedef {import('../../lunebar/services/svc.js').SensorsService} SensorsService
 * @typedef {import('./shared.js').History} History
 *
 * @typedef {object} DetailsOptions
 * @property {SystemService} [source] a service in place of `svc.system`
 * @property {SensorsService} [sensors] a service in place of `svc.sensors`
 * @property {History} [history] the CPU graph's values and the span they cover
 * @property {unknown} [warning] a message, or a signal or function of one: the banner
 * @property {string[]} [readings] these readings' ids, in place of a row per chip
 * @property {unknown[]} [extra] sections of the config's own, after the rest
 */

/** Where memory and disks turn caution and danger on their bars, as `w.system`'s levels. */
const MARKS = { warning: 80, critical: 95 };

/**
 * The dropdown's content.
 *
 * @param {DetailsOptions} [options]
 */
export function system_details(options = {}) {
    const s = /** @type {SystemService} */ (service_of(options.source, 'system'));
    const t = /** @type {SensorsService} */ (service_of(options.sensors, 'sensors'));
    return w.panel({
        class: 'system_details',
        title: hostname,
        subtitle: () => s.cpu_model.get() ?? '',
        icon: icon.cpu,
        actions: [
            w.chip(() => uptime_text(String(s.uptime.get())) ?? '', {
                class: 'uptime',
                visible: () => s.uptime.get() !== null,
            }),
        ],
        body: [
            warning_banner(options.warning),
            cpu_section(s, t, options.history),
            memory_section(s),
            sensors_list({ source: t, readings: options.readings }),
            disks_section(s),
            processes_section(s),
            ...(options.extra ?? []),
        ],
    });
}

/** @param {unknown} warning */
function warning_banner(warning) {
    return w.message({
        icon: icon.alert,
        title: () => warning_text(warning) ?? '',
        tone: 'danger',
        visible: () => warning_text(warning) !== null,
    });
}

/**
 * Usage as the figure, threads and clock under it, temperature and load beside it; a bar per
 * thread; the history, captioned with its span.
 *
 * @param {SystemService} s
 * @param {SensorsService} t
 * @param {History | undefined} history
 */
function cpu_section(s, t, history) {
    const values = history_values(history, s);
    // A `history` of the config's own names its span, or has none: ours is 60 readings.
    const span = () => (history ? (history.seconds ?? null) : s.interval.get() * 60);
    return w.section('CPU', [
        w.row(
            [
                w.stat('Usage', () => format.percent(s.cpu.get()), {
                    detail: () => threads_line(s),
                    hexpand: true,
                }),
                w.facts(() => cpu_facts(s, t)),
            ],
            { gap: 'lg' },
        ),
        // A level bar per thread, its track drawn: an idle thread still shows its column.
        w.row(
            [
                w.each(
                    s.cores,
                    (/** @type {import('../../lunebar/services/svc.js').SystemCore} */ c) =>
                        w.progress(() => c.usage.get() ?? 0, {
                            orientation: 'vertical',
                            hexpand: true,
                            tooltip: () => `${c.id}: ${format.percent(c.usage.get())}`,
                        }),
                ),
            ],
            { class: 'cores', gap: 'xs', homogeneous: true },
        ),
        w.graph(values, { kind: 'area', min: 0, max: 100, class: 'history' }),
        w.label(() => `Last ${format.duration(span())}`, {
            class: 'span',
            emphasis: 'muted',
            xalign: 0,
            visible: () => span() !== null,
        }),
    ]);
}

/**
 * "16 threads · 3.60 GHz", the clock while known.
 *
 * @param {SystemService} s
 */
export function threads_line(s) {
    const threads = s.threads.get();
    const hz = s.cpu_frequency.get();
    const parts = [
        threads !== null ? `${threads} ${threads === 1 ? 'thread' : 'threads'}` : null,
        hz !== null ? `${(hz / 1e9).toFixed(2)} GHz` : null,
    ];
    return parts.filter((p) => p !== null).join(' · ');
}

/**
 * The CPU's temperature, while a sensor gives one, and the load averages.
 *
 * @param {SystemService} s
 * @param {SensorsService} t
 * @returns {[string, string][]}
 */
function cpu_facts(s, t) {
    const degrees = t.temperature.get();
    const load = s.load.get();
    /** @type {[string, string][]} */
    const facts = [];
    if (degrees !== null) facts.push(['Temperature', format.celsius(degrees)]);
    if (load?.length) facts.push(['Load', load.map((l) => l.toFixed(2)).join(' ')]);
    return facts;
}

/**
 * Used of total as one block, with the cache and swap in its note.
 *
 * @param {SystemService} s
 */
function memory_section(s) {
    const m = s.memory;
    return w.section('Memory', [
        w.stat('Used', () => format.percent(m.percent.get()), {
            note: () => memory_note(s),
            progress: () => m.percent.get() ?? 0,
            marks: MARKS,
        }),
    ]);
}

/**
 * "11.2 GiB of 31.2 GiB · cache 6.1 GiB · swap 0.4 GiB of 8 GiB".
 *
 * @param {SystemService} s
 */
export function memory_note(s) {
    const { memory: m, swap } = s;
    const parts = [
        `${format.bytes(m.used.get())} of ${format.bytes(m.total.get())}`,
        m.cached.get() !== null ? `cache ${format.bytes(m.cached.get())}` : null,
        swap.total.get()
            ? `swap ${format.bytes(swap.used.get())} of ${format.bytes(swap.total.get())}`
            : null,
    ];
    return parts.filter((p) => p !== null).join(' · ');
}

/**
 * A row per mounted device: its use as a bar.
 *
 * @param {SystemService} s
 */
function disks_section(s) {
    return w.section(
        'Disks',
        [
            w.each(s.disks, (/** @type {import('../../lunebar/services/svc.js').SystemDisk} */ d) =>
                w.stat(d.mount, () => format.percent(d.percent.get()), {
                    note: () => `${format.bytes(d.used.get())} of ${format.bytes(d.total.get())}`,
                    progress: () => d.percent.get() ?? 0,
                    marks: MARKS,
                }),
            ),
        ],
        { visible: () => s.disks.get().length > 0 },
    );
}

/**
 * The busiest processes: CPU as the bar, their memory beside it. CPU is a share of one thread,
 * as `top` counts it: a process on two threads reads 200%, its bar full.
 *
 * @param {SystemService} s
 */
function processes_section(s) {
    const cpu = (/** @type {number} */ n) => `${n.toFixed(1)}%`;
    return w.section(
        'Top processes',
        [
            w.each(
                s.processes,
                (/** @type {import('../../lunebar/services/svc.js').SystemProcess} */ p) =>
                    w.row(
                        [
                            w.ranked(p.name, p.cpu, { format: cpu, hexpand: true }),
                            w.label(() => format.bytes(p.memory.get()), {
                                class: 'memory',
                                xalign: 1,
                            }),
                        ],
                        { gap: 'sm' },
                    ),
            ),
            // Empty until the second scan, 250 ms after opening.
        ],
        { visible: () => s.processes.get().length > 0 },
    );
}
