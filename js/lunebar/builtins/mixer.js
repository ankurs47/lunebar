// The mixer (builtins.md, `w.volume`'s dropdown; `bar.dropdowns.mixer`), as the reference's quick
// settings show sound: the output's level in one row, a mute chip, the name over the slider, the
// percent, and a chevron that unfolds the details in place: "Play on" with the sinks when there
// are several (and the ports of a device that has several), the input's level and its sources,
// and a level per app playing. Built per open, so the streams feed runs only while it shows.
import { icon, state, w } from '../index.js';
import { service_of } from './source.js';

/**
 * @typedef {import('../svc.js').AudioService} AudioService
 * @typedef {import('../svc.js').AudioDevice} AudioDevice
 * @typedef {import('../svc.js').AudioStream} AudioStream
 * @typedef {import('../signal.js').Signal} Signal
 *
 * @typedef {object} MixerOptions
 * @property {boolean} [streams] the apps' sliders; `true`
 * @property {boolean} [inputs] the microphone's slider and sources; `true`
 * @property {DeviceIcon} [device_icon] where the devices' kind shows; `'replace'`
 * @property {object} [source] a service in place of `svc.audio`
 *
 * @typedef {'replace' | 'beside' | false} DeviceIcon where an output's kind (headphones,
 *   speaker, ...) shows: in place of the level icon, beside it, or nowhere
 *
 * @typedef {{ id: Signal, name: Signal, available: Signal }} Port a device's port, as `w.each`
 *   hands it over
 *
 * @typedef {{ id: string, kind?: string | null }} PortValue a device's port, as its `ports` hold it
 */

/** @param {unknown} v */
export const device_icon_option = (v) =>
    v === 'replace' || v === 'beside' || v === false ? null : "'replace', 'beside' or false";

/**
 * The mixer's content.
 *
 * @param {MixerOptions} [options]
 */
export function mixer({ streams = true, inputs = true, device_icon = 'replace', source } = {}) {
    // A source is any object with the fields the mixer reads, a test's fake included.
    const audio = /** @type {AudioService} */ (
        service_of(/** @type {AudioService | undefined} */ (source), 'audio')
    );
    const unfolded = state(false);
    const parts = [play_on(audio, device_icon !== false)];
    if (inputs) parts.push(input_section(audio, device_icon !== false));
    if (streams) parts.push(streams_section(audio));
    const details = () =>
        choices(audio.sinks.get()) ||
        (inputs && audio.source.get() !== null) ||
        (streams && audio.streams.get().length > 0);
    return w.column(
        [
            output_row(audio, device_icon, chevron(unfolded, details)),
            w.revealer(() => unfolded.get() && details(), w.column(parts, { class: 'details' }), {
                transition: 'slide_down',
            }),
        ],
        { class: 'mixer' },
    );
}

/**
 * The button that unfolds the details, shown while there are any; CSS turns it down.
 *
 * @param {import('../signal.js').State<boolean>} unfolded
 * @param {() => boolean} details
 */
function chevron(unfolded, details) {
    return w.button(w.icon(icon.chevron_right), {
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
 * @param {AudioDevice | null} device
 */
function device_name(device) {
    return (device?.short_name ?? device?.name)?.get() ?? null;
}

/** The embedded icon for each word an output's icon name, form factor or port type uses. */
const KIND_ICONS = /** @type {Record<string, keyof typeof icon>} */ ({
    headphones: 'headphones',
    headphone: 'headphones',
    headset: 'headset',
    handsfree: 'headset',
    'hands-free': 'headset',
    speaker: 'speaker',
    speakers: 'speaker',
    hifi: 'speaker',
    portable: 'speaker',
    hdmi: 'tv',
    tv: 'tv',
    display: 'tv',
});

/**
 * The icon for what a device is (headphones, speaker, ...): from its icon name (such as
 * `audio-headphones-bluetooth`), else its form factor, else its active port's type; `null` where
 * none says.
 *
 * @param {AudioDevice | null} device
 */
export function kind_icon(device) {
    if (!device) return null;
    // A signal's value is untyped; `ports` holds the service's port objects.
    const active = /** @type {PortValue[]} */ (device.ports.get()).find(
        (p) => p.id === device.port.get(),
    );
    const words = [
        ...String(device.icon?.get() ?? '').split('-'),
        device.form_factor?.get(),
        active?.kind,
    ];
    const name = words.map((word) => KIND_ICONS[String(word)]).find(Boolean);
    return name ? icon[name] : null;
}

/**
 * The output's icon: its level, or with `'replace'` its kind where known; muted shows muted.
 *
 * @param {AudioService} audio
 * @param {DeviceIcon} device_icon
 */
export function output_icon(audio, device_icon) {
    const level = icon.volume(audio.volume.get(), audio.muted.get());
    if (device_icon !== 'replace' || level === icon.volume_muted) return level;
    return kind_icon(audio.sink.get()) ?? level;
}

/**
 * The output's level, and the chevron after it.
 *
 * @param {AudioService} audio
 * @param {DeviceIcon} device_icon
 * @param {unknown} chevron
 */
function output_row(audio, device_icon, chevron) {
    const level = w.level(audio.volume, {
        icon: () => output_icon(audio, device_icon),
        name: () => device_name(audio.sink.get()) ?? 'No output',
        muted: audio.muted,
        max: max_of(audio),
        hexpand: true,
    });
    return w.row([level, chevron], { class: 'output' });
}

/**
 * @param {AudioService} audio
 * @param {boolean} kinds each device's kind icon beside its name
 */
function play_on(audio, kinds) {
    const row_of = (/** @type {AudioDevice} */ d) => device_row(d, kinds);
    return w.section('Play on', [w.each(audio.sinks, row_of)], {
        class: 'sinks',
        visible: () => choices(audio.sinks.get()),
    });
}

/**
 * @param {AudioService} audio
 * @param {boolean} kinds each source's kind icon beside its name
 */
function input_section(audio, kinds) {
    const row_of = (/** @type {AudioDevice} */ d) => device_row(d, kinds);
    const level = w.level(audio.mic_volume, {
        icon: () => (audio.mic_muted.get() ? icon.mic_muted : icon.mic),
        name: () => device_name(audio.source.get()) ?? '',
        muted: audio.mic_muted,
        max: max_of(audio),
    });
    const sources = w.show(
        () => choices(audio.sources.get()),
        w.column([w.each(audio.sources, row_of)]),
    );
    return w.section('Input', [level, sources], {
        class: 'input',
        visible: () => audio.source.get() !== null,
    });
}

/** @param {AudioService} audio */
function streams_section(audio) {
    const row_of = (/** @type {AudioStream} */ s) => stream_row(s, max_of(audio));
    return w.section('Applications', [w.each(audio.streams, row_of)], {
        class: 'streams',
        visible: () => audio.streams.get().length > 0,
    });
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
 * A sink or source to pick: a check while it's the default, its kind's icon with `kinds`, and its
 * name; its ports below when it has several.
 *
 * @param {AudioDevice} device
 * @param {boolean} kinds
 */
function device_row(device, kinds) {
    // Fills the row and ellipsizes, never widening the mixer (see w.level's names).
    const name = w.label(() => device.name.get(), { xalign: 0, max_chars: 1, hexpand: true });
    const check = w.icon(() => (device.default.get() ? icon.check : null));
    const kind = () => kind_icon(device);
    const parts = kinds
        ? [check, w.icon(kind, { class: 'kind', visible: () => !!kind() }), name]
        : [check, name];
    return w.column([
        w.button(w.row(parts), {
            class: { device: true, current: device.default },
            on_click: () => device.make_default(),
        }),
        w.show(
            () => device.ports.get().length > 1,
            w.row([w.each(device.ports, (/** @type {Port} */ p) => port_button(device, p))], {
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
    return w.button(w.label(port.name), {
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
    const app_icon = () => {
        const id = stream.app_id.get();
        return id === null ? null : icon.app(id);
    };
    return w.level(stream.volume, {
        icon: app_icon,
        name: app,
        subtitle: title,
        muted: stream.muted,
        max,
        class: 'stream',
    });
}
