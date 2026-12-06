// The mixer (builtins.md, `w.volume`'s dropdown; `bar.dropdowns.mixer`): the output's name and
// level in a header; its slider with a mute toggle; "Play on" with the sinks when there are
// several, and the ports of a device that has several; the input's slider and its sources; and a
// slider and mute per app playing. Built per open, so the streams feed runs only while it shows.
import { icon } from '../icons/icon.js';
import { svc } from '../svc.js';
import { column, row } from '../widgets/box.js';
import { show } from '../widgets/branch.js';
import { button } from '../widgets/button.js';
import { each } from '../widgets/each.js';
import { icon as icon_widget } from '../widgets/icon.js';
import { label } from '../widgets/label.js';
import { slider } from '../widgets/slider.js';
import { app_icon } from './windows.js';

/**
 * @typedef {import('../svc.js').AudioService} AudioService
 * @typedef {import('../svc.js').AudioDevice} AudioDevice
 * @typedef {import('../svc.js').AudioStream} AudioStream
 * @typedef {import('../svc.js').Writable} Writable
 * @typedef {import('../signal.js').Signal} Signal
 *
 * @typedef {object} MixerOptions
 * @property {boolean} [streams] the apps' sliders; `true`
 * @property {boolean} [inputs] the microphone's slider and sources; `true`
 * @property {object} [source] a service in place of `svc.audio`
 */

/**
 * The mixer's content.
 *
 * @param {MixerOptions} [options]
 */
export function mixer({ streams = true, inputs = true, source } = {}) {
    const audio = /** @type {AudioService} */ (source ?? svc.audio);
    const sections = [header(audio), output_section(audio)];
    if (inputs) sections.push(input_section(audio));
    if (streams) sections.push(streams_section(audio));
    return column(sections, { class: 'mixer' });
}

/** @param {AudioService} audio */
function header(audio) {
    const name = () =>
        /** @type {AudioDevice | null} */ (audio.sink.get())?.name.get() ?? 'No output';
    const level = () => (audio.muted.get() ? 'Muted' : format_percent(audio.volume.get()));
    return row(
        [
            icon_widget(() => icon.volume(audio.volume.get(), audio.muted.get())),
            column([label('Sound', { class: 'title' }), label(name, { class: 'subtitle' })], {
                hexpand: true,
            }),
            label(level, { class: { pill: true, muted: audio.muted } }),
        ],
        { class: 'header' },
    );
}

/** @param {AudioService} audio */
function output_section(audio) {
    const shown = () => icon.volume(audio.volume.get(), audio.muted.get());
    const several = () => choices(audio.sinks.get());
    return column(
        [
            label('Output', { class: 'caption' }),
            level_row(audio.volume, audio.muted, shown, max_of(audio)),
            show(
                several,
                column([label('Play on', { class: 'caption' }), each(audio.sinks, device_row)]),
            ),
        ],
        { class: 'section output', visible: () => audio.sink.get() !== null },
    );
}

/** @param {AudioService} audio */
function input_section(audio) {
    const shown = () => (audio.mic_muted.get() ? icon.mic_muted : icon.mic);
    const several = () => choices(audio.sources.get());
    return column(
        [
            label('Input', { class: 'caption' }),
            level_row(audio.mic_volume, audio.mic_muted, shown, max_of(audio)),
            show(several, column([each(audio.sources, device_row)])),
        ],
        { class: 'section input', visible: () => audio.source.get() !== null },
    );
}

/**
 * Whether there's anything to pick: several devices, or one with several ports (a laptop's
 * speakers and headphones).
 *
 * @param {AudioDevice[]} devices
 */
function choices(devices) {
    return devices.length > 1 || devices.some((d) => d.ports.get().length > 1);
}

/**
 * The highest level a slider reaches: `svc.audio.max_volume`, or 100 for a `source` without it.
 *
 * @param {AudioService} audio
 * @returns {Signal | number}
 */
export function max_of(audio) {
    return audio.max_volume ?? 100;
}

/**
 * `level` as `'40%'`, or `'—'` while it's unknown.
 *
 * @param {number} level
 */
export function format_percent(level) {
    return Number.isFinite(level) ? `${Math.round(level)}%` : '—';
}

/** @param {AudioService} audio */
function streams_section(audio) {
    const row_of = (/** @type {AudioStream} */ s) => stream_row(s, max_of(audio));
    return column([label('Applications', { class: 'caption' }), each(audio.streams, row_of)], {
        class: 'section streams',
        visible: () => audio.streams.get().length > 0,
    });
}

/**
 * A slider with a mute toggle before it and the percent after.
 *
 * @param {Writable} level
 * @param {Writable} muted
 * @param {() => unknown} shown the toggle's icon
 * @param {Signal | number} max
 */
function level_row(level, muted, shown, max) {
    return row(
        [
            button(icon_widget(shown), {
                class: { mute: true, muted },
                tooltip: () => (muted.get() ? 'Unmute' : 'Mute'),
                on_click: () => muted.set(!muted.peek()),
            }),
            slider(() => (Number.isFinite(level.get()) ? level.get() : 0), {
                max,
                hexpand: true,
                on_change: (/** @type {number} */ v) => level.set(v),
            }),
            label(() => format_percent(level.get()), { class: 'percent' }),
        ],
        { class: 'level' },
    );
}

/**
 * A sink or source to pick, marked while it's the default, with its ports when it has several.
 *
 * @param {AudioDevice} device
 */
function device_row(device) {
    // `w.each` hands a plain item's fields to its row as signals.
    const port_button = (/** @type {{ id: Signal, name: Signal, available: Signal }} */ p) =>
        button(label(p.name), {
            class: { port: true, active: () => device.port.get() === p.id.get() },
            sensitive: p.available,
            on_click: () => device.port.set(p.id.peek()),
        });
    return column([
        button(
            label(() => device.name.get(), { max_chars: 40 }),
            {
                class: { device: true, current: device.default },
                on_click: () => device.make_default(),
            },
        ),
        show(
            () => device.ports.get().length > 1,
            row([each(device.ports, port_button)], { class: 'ports' }),
        ),
    ]);
}

/**
 * An app's row: its icon, name and media title, a mute toggle and its slider.
 *
 * @param {AudioStream} stream
 * @param {Signal | number} max
 */
function stream_row(stream, max) {
    const app = () => stream.app.get() ?? 'Unknown app';
    const shown = () => icon.volume(stream.volume.get(), stream.muted.get());
    return column(
        [
            row(
                [
                    app_icon(() => stream.app_id.get()),
                    column([
                        label(app, { class: 'title', max_chars: 40 }),
                        label(() => stream.title.get() ?? '', {
                            class: 'subtitle',
                            max_chars: 40,
                            visible: () =>
                                Boolean(stream.title.get()) && stream.title.get() !== app(),
                        }),
                    ]),
                ],
                { class: 'app' },
            ),
            level_row(stream.volume, stream.muted, shown, max),
        ],
        { class: 'stream' },
    );
}
