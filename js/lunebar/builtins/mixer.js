// The mixer (builtins.md, `w.volume`'s dropdown; `bar.dropdowns.mixer`), as the reference's quick
// settings show sound: the output's level in one row, a mute chip, the name over the slider, the
// percent, and a chevron that unfolds the details in place: "Play on" with the sinks when there
// are several (and the ports of a device that has several), the input's level and its sources,
// and a level per app playing. Built per open, so the streams feed runs only while it shows.
import { icon } from '../icons/icon.js';
import { State } from '../signal.js';
import { svc } from '../svc.js';
import { column, row } from '../widgets/box.js';
import { show } from '../widgets/branch.js';
import { button } from '../widgets/button.js';
import { each } from '../widgets/each.js';
import { icon as icon_widget } from '../widgets/icon.js';
import { label } from '../widgets/label.js';
import { revealer } from '../widgets/revealer.js';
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
 *
 * @typedef {object} Level one slider's row
 * @property {Writable} level
 * @property {Writable} muted
 * @property {unknown} chip the mute chip's content: an icon widget
 * @property {() => string} title
 * @property {() => string | null} [subtitle] after the title, dimmed
 * @property {unknown} [trailing] a widget after the percent
 *
 * @typedef {{ id: Signal, name: Signal, available: Signal }} Port a device's port, as `w.each`
 *   hands it over
 */

/** The longest device or app name shown before it's cut short. */
const NAME_CHARS = 34;

/**
 * The mixer's content.
 *
 * @param {MixerOptions} [options]
 */
export function mixer({ streams = true, inputs = true, source } = {}) {
    const audio = /** @type {AudioService} */ (source ?? svc.audio);
    const unfolded = new State(false);
    const parts = [play_on(audio)];
    if (inputs) parts.push(input_section(audio));
    if (streams) parts.push(streams_section(audio));
    const details = () =>
        choices(audio.sinks.get()) ||
        (inputs && audio.source.get() !== null) ||
        (streams && audio.streams.get().length > 0);
    return column(
        [
            output_row(audio, chevron(unfolded, details)),
            revealer(() => unfolded.get() && details(), column(parts, { class: 'details' }), {
                transition: 'slide_down',
            }),
        ],
        { class: 'mixer' },
    );
}

/**
 * The button that unfolds the details, shown while there are any; CSS turns it down.
 *
 * @param {State} unfolded
 * @param {() => boolean} details
 */
function chevron(unfolded, details) {
    return button(icon_widget(icon.chevron_right), {
        class: { chevron: true, unfolded },
        valign: 'center',
        visible: details,
        tooltip: () => (unfolded.get() ? 'Hide details' : 'Show details'),
        on_click: () => unfolded.set(!unfolded.peek()),
    });
}

/**
 * A level row's title: the device's short name, or its name from a `source` without one; the
 * details list it by its full name.
 *
 * @param {unknown} device an `AudioDevice` or null
 */
function device_name(device) {
    const d = /** @type {AudioDevice | null} */ (device);
    return (d?.short_name ?? d?.name)?.get() ?? null;
}

/**
 * @param {AudioService} audio
 * @param {unknown} trailing
 */
function output_row(audio, trailing) {
    const output = {
        level: audio.volume,
        muted: audio.muted,
        chip: icon_widget(() => icon.volume(audio.volume.get(), audio.muted.get())),
        title: () => device_name(audio.sink.get()) ?? 'No output',
        trailing,
    };
    return column([level_row(output, max_of(audio))], { class: 'output' });
}

/** @param {AudioService} audio */
function play_on(audio) {
    return section('Play on', 'sinks', () => choices(audio.sinks.get()), [
        each(audio.sinks, device_row),
    ]);
}

/** @param {AudioService} audio */
function input_section(audio) {
    const input = {
        level: audio.mic_volume,
        muted: audio.mic_muted,
        chip: icon_widget(() => (audio.mic_muted.get() ? icon.mic_muted : icon.mic)),
        title: () => device_name(audio.source.get()) ?? '',
    };
    return section('Input', 'input', () => audio.source.get() !== null, [
        level_row(input, max_of(audio)),
        show(() => choices(audio.sources.get()), column([each(audio.sources, device_row)])),
    ]);
}

/** @param {AudioService} audio */
function streams_section(audio) {
    const row_of = (/** @type {AudioStream} */ s) => stream_row(s, max_of(audio));
    return section('Applications', 'streams', () => audio.streams.get().length > 0, [
        each(audio.streams, row_of),
    ]);
}

/**
 * One part of the details: its caption over its rows.
 *
 * @param {string} name
 * @param {string} kind its class
 * @param {() => boolean} visible
 * @param {unknown[]} rows
 */
function section(name, kind, visible, rows) {
    return column([caption(name), ...rows], { class: `section ${kind}`, visible });
}

/** @param {string} text */
function caption(text) {
    return label(text, { class: 'caption', xalign: 0 });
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

/**
 * A mute chip, the name over the slider, and the percent after; muted, the chip's icon says so.
 *
 * @param {Level} level
 * @param {Signal | number} max
 */
function level_row({ level, muted, chip, title, subtitle, trailing }, max) {
    const percent = () => format_percent(level.get());
    return row(
        [
            button(chip, {
                class: 'mute',
                valign: 'center',
                tooltip: () => (muted.get() ? 'Unmute' : 'Mute'),
                on_click: () => muted.set(!muted.peek()),
            }),
            column([names(title, subtitle), level_slider(level, max)], { hexpand: true }),
            label(percent, { class: 'percent', xalign: 1 }),
            ...(trailing ? [trailing] : []),
        ],
        { class: { level: true, muted } },
    );
}

/**
 * @param {() => string} title
 * @param {(() => string | null) | undefined} subtitle
 */
function names(title, subtitle) {
    const shown = [label(title, { class: 'name', xalign: 0, max_chars: NAME_CHARS })];
    if (subtitle) {
        const text = () => subtitle() ?? '';
        const options = { class: 'subtitle', xalign: 0, max_chars: NAME_CHARS, hexpand: true };
        shown.push(label(text, { ...options, visible: () => text() !== '' }));
    }
    return row(shown, { class: 'names' });
}

/**
 * @param {Writable} level
 * @param {Signal | number} max
 */
function level_slider(level, max) {
    return slider(() => (Number.isFinite(level.get()) ? level.get() : 0), {
        max,
        hexpand: true,
        on_change: (/** @type {number} */ v) => level.set(v),
    });
}

/**
 * A sink or source to pick: a check while it's the default, and its name; its ports below when it
 * has several.
 *
 * @param {AudioDevice} device
 */
function device_row(device) {
    const name = label(() => device.name.get(), { xalign: 0, max_chars: NAME_CHARS + 4 });
    return column([
        button(row([icon_widget(() => (device.default.get() ? icon.check : null)), name]), {
            class: { device: true, current: device.default },
            on_click: () => device.make_default(),
        }),
        show(
            () => device.ports.get().length > 1,
            row([each(device.ports, (/** @type {Port} */ p) => port_button(device, p))], {
                class: 'ports',
            }),
        ),
    ]);
}

/**
 * One of a device's ports; `w.each` hands a plain item's fields to its row as signals.
 *
 * @param {AudioDevice} device
 * @param {Port} port
 */
function port_button(device, port) {
    return button(label(port.name), {
        class: { port: true, active: () => device.port.get() === port.id.get() },
        sensitive: port.available,
        on_click: () => device.port.set(port.id.peek()),
    });
}

/**
 * An app's level: its icon in the chip, its name and media title over the slider.
 *
 * @param {AudioStream} stream
 * @param {Signal | number} max
 */
function stream_row(stream, max) {
    const app = () => stream.app.get() ?? 'Unknown app';
    const title = () => {
        const t = stream.title.get();
        return t && t !== app() ? t : null;
    };
    const level = { level: stream.volume, muted: stream.muted, title: app, subtitle: title };
    return column([level_row({ ...level, chip: app_icon(() => stream.app_id.get()) }, max)], {
        class: 'stream',
    });
}
