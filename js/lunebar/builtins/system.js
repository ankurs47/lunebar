// `w.system` (builtins.md): CPU, memory and the CPU's temperature on the bar as `w.meter`s, each
// toned by its `levels`; `graph` adds the CPU history, from `svc.system.cpu_history` or the
// `history` option (another source, such as Prometheus). `warning`, a config's own (a pump fan
// stopped), adds a danger icon with its message in the tooltip and a banner in the dropdown
// (system_details.js), which a click opens. Hidden while /proc can't be read.

import { check, format, icon, w } from '../index.js';
import { uptime_text } from './power_menu.js';
import { service_of, service_with } from './source.js';
import { system_details } from './system_details.js';

/**
 * @typedef {import('../svc.js').SystemService} SystemService
 * @typedef {import('../svc.js').SensorsService} SensorsService
 * @typedef {'cpu' | 'memory' | 'temperature'} Stat
 * @typedef {{ warning?: number, danger?: number }} Thresholds
 * @typedef {{ values: import('../signal.js').Signal<number[]> | (() => number[]),
 *   seconds?: number }} History
 */

/** @type {Stat[]} */
const STATS = ['cpu', 'memory', 'temperature'];

/** Where a stat turns caution and danger, where `levels` doesn't say. */
const LEVELS = {
    cpu: { warning: 80, danger: 95 },
    memory: { warning: 80, danger: 95 },
    // Without a level of the sensor's own (`high`, `critical`).
    temperature: { warning: 80, danger: 90 },
};

/** @param {unknown} v */
const is_stat = (v) => STATS.includes(/** @type {Stat} */ (v));

/**
 * An object, not an array: `[]` has no entries to fail.
 *
 * @param {unknown} v
 * @returns {v is object}
 */
const is_object = (v) => typeof v === 'object' && v !== null && !Array.isArray(v);

/** @type {import('../checks.js').Check} */
const thresholds_check = (v) =>
    is_object(v) &&
    Object.entries(v).every(
        ([k, t]) => (k === 'warning' || k === 'danger') && typeof t === 'number',
    )
        ? null
        : 'thresholds, such as { warning: 90, danger: 100 }';

/**
 * An object of `item`s by stat name.
 *
 * @param {import('../checks.js').Check} item
 * @param {string} expected
 * @returns {import('../checks.js').Check}
 */
const by_stat = (item, expected) => (v) =>
    is_object(v) && Object.entries(v).every(([k, i]) => is_stat(k) && item(i) === null)
        ? null
        : expected;

/** @type {import('../checks.js').Check} */
export const history_check = (v) => {
    const own = (/** @type {string} */ key) =>
        is_object(v) && Object.hasOwn(v, key) ? Reflect.get(v, key) : undefined;
    const values = own('values');
    const seconds = own('seconds');
    const readable = typeof values === 'function' || check.signal(values) === null;
    const spans = seconds === undefined || (typeof seconds === 'number' && seconds > 0);
    return readable && spans ? null : '{ values, seconds }: a signal or function of numbers';
};

/**
 * `w.system({ show, levels, format, graph, history, warning, source, sensors })`.
 */
export const system = w.define('system', {
    options: {
        show: check.list_of(check.one_of(...STATS)),
        levels: by_stat(thresholds_check, '{ temperature: { warning: 90, danger: 100 } }'),
        format: by_stat(check.callback, '{ memory: (percent) => text }: a function by stat'),
        graph: check.boolean,
        history: history_check,
        warning: check.optional(check.string),
        source: service_with('cpu'),
        sensors: service_with('temperature'),
    },
    fixed: ['show', 'levels', 'format', 'graph', 'history', 'source', 'sensors'],
    render(_, options) {
        const { show = ['cpu', 'memory'], graph = false, warning } = options;
        const s = /** @type {SystemService} */ (service_of(options.source, 'system'));
        // Only where the temperature is shown: `svc.sensors` isn't even created otherwise.
        const t = show.includes('temperature')
            ? /** @type {SensorsService} */ (service_of(options.sensors, 'sensors'))
            : null;
        const values = history_values(options.history, s);
        // On every part: a meter's own tooltip, its bare value, would cover the row's.
        const tooltip = {
            title: () => summary(s, t, warning_text(warning)),
            hints: { click: 'see CPU, memory, sensors, disks and processes' },
        };
        // `show` passed its check: each is a Stat.
        const parts = show.map((/** @type {Stat} */ stat) => meter(stat, s, t, options, tooltip));
        if (graph) parts.splice(show.indexOf('cpu') + 1, 0, cpu_graph(values, tooltip));
        parts.push(alert_icon(warning, tooltip));
        return w.row(parts, {
            visible: s.available,
            class: { warned: () => warning_text(warning) !== null },
            tooltip,
            dropdown: w.dropdown(() =>
                system_details({
                    source: options.source,
                    sensors: options.sensors,
                    history: options.history,
                    warning,
                }),
            ),
        });
    },
});

/**
 * The meter for `stat`: its icon, value and tone.
 *
 * @param {Stat} stat
 * @param {SystemService} s
 * @param {SensorsService | null} t null unless the temperature is shown
 * @param {{ levels?: Partial<Record<Stat, Thresholds>>,
 *   format?: Partial<Record<Stat, (v: number) => string>> }} options
 * @param {object} tooltip the widget's
 */
function meter(stat, s, t, { levels = {}, format: formats = {} }, tooltip) {
    const value = {
        cpu: () => s.cpu.get(),
        memory: () => s.memory.percent.get(),
        temperature: () => t?.temperature.get() ?? null,
    }[stat];
    const thresholds = () => levels[stat] ?? own_levels(stat, t);
    const text = formats[stat] ?? (stat === 'temperature' ? 'celsius' : 'percent');
    return w.meter(icon[stat], value, {
        class: stat,
        format: text,
        tone: () => level(value(), thresholds()),
        visible: () => value() !== null,
        tooltip,
    });
}

/**
 * A stat's levels: the CPU sensor's own `high` and `critical` for its temperature, else LEVELS.
 *
 * @param {Stat} stat
 * @param {SensorsService | null} t
 * @returns {Thresholds}
 */
function own_levels(stat, t) {
    if (stat !== 'temperature') return LEVELS[stat];
    const cpu = t?.cpu.get();
    return {
        warning: cpu?.high.get() ?? LEVELS.temperature.warning,
        danger: cpu?.critical.get() ?? LEVELS.temperature.danger,
    };
}

/**
 * The tone `v` reaches: `danger`, `warning` or none.
 *
 * @param {number | null} v
 * @param {Thresholds} t
 * @returns {'danger' | 'warning' | null}
 */
export function level(v, t) {
    if (v === null) return null;
    if (t.danger !== undefined && v >= t.danger) return 'danger';
    if (t.warning !== undefined && v >= t.warning) return 'warning';
    return null;
}

/**
 * The CPU history's values: the `history` option's, else the service's.
 *
 * @param {History | undefined} history
 * @param {SystemService} s
 * @returns {() => number[]}
 */
export function history_values(history, s) {
    const values = history?.values;
    if (values === undefined) return () => s.cpu_history.get();
    return typeof values === 'function' ? values : () => values.get();
}

/**
 * @param {() => number[]} values
 * @param {object} tooltip the widget's
 */
function cpu_graph(values, tooltip) {
    return w.graph(values, { kind: 'area', min: 0, max: 100, class: 'cpu-graph', tooltip });
}

/**
 * The danger icon shown while the config's warning holds.
 *
 * @param {unknown} warning
 * @param {object} tooltip the widget's
 */
function alert_icon(warning, tooltip) {
    return w.icon(icon.alert, {
        // Not `.warning`: that's the state vocabulary's caution colour.
        class: 'alert',
        tone: 'danger',
        visible: () => warning_text(warning) !== null,
        tooltip,
    });
}

/**
 * The warning's message, or null; reading it subscribes the computation running now.
 *
 * @param {unknown} warning a string, null, or a signal or function of one
 * @returns {string | null}
 */
export function warning_text(warning) {
    let v = warning;
    if (typeof v === 'function') v = v();
    else if (check.signal(v) === null) v = /** @type {{ get(): unknown }} */ (v).get();
    return typeof v === 'string' && v !== '' ? v : null;
}

/**
 * The warning first, the CPU's model, then a line each: CPU with its threads and load, memory
 * with its cache, swap when there is some, the CPU's temperature when known (and `t` given), and
 * the uptime. Only `totals` fields: hovering starts no costlier reads.
 *
 * @param {SystemService} s
 * @param {SensorsService | null} t
 * @param {string | null} warning
 */
export function summary(s, t, warning) {
    const degrees = t?.temperature.get() ?? null;
    const lines = [
        warning,
        s.cpu_model.get(),
        cpu_line(s),
        memory_line(s),
        s.swap.total.get()
            ? `Swap ${format.percent(s.swap.percent.get())} · ${format.bytes(s.swap.used.get())} of ${format.bytes(s.swap.total.get())}`
            : null,
        degrees !== null ? `Temperature ${format.celsius(degrees)}` : null,
        // `up 3d 4h` as a line of its own: `Up 3d 4h`.
        uptime_text(String(s.uptime.get()))?.replace(/^u/, 'U') ?? null,
    ];
    return lines.filter((l) => l !== null).join('\n');
}

/**
 * "CPU 23% · 16 threads · load 1.50 1.25 1.00".
 *
 * @param {SystemService} s
 */
function cpu_line(s) {
    const threads = s.threads.get();
    const load = s.load.get();
    const parts = [
        `CPU ${format.percent(s.cpu.get())}`,
        threads !== null ? `${threads} threads` : null,
        load?.length ? `load ${load.map((l) => l.toFixed(2)).join(' ')}` : null,
    ];
    return parts.filter((p) => p !== null).join(' · ');
}

/**
 * "Memory 36% · 11.2 GiB of 31.2 GiB · cache 6.1 GiB".
 *
 * @param {SystemService} s
 */
function memory_line(s) {
    const m = s.memory;
    const parts = [
        `Memory ${format.percent(m.percent.get())}`,
        `${format.bytes(m.used.get())} of ${format.bytes(m.total.get())}`,
        m.cached.get() !== null ? `cache ${format.bytes(m.cached.get())}` : null,
    ];
    return parts.filter((p) => p !== null).join(' · ');
}
