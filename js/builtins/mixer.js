// The mixer (builtins.md, `w.volume`'s dropdown; `bar.dropdowns.mixer`), as the reference's quick
// settings show sound: the output's level in one row, a mute chip, the name over the slider, the
// percent, and a chevron that unfolds the details in place: "Play on" with the sinks when there
// are several (and the ports of a device that has several), the input's level and its sources,
// and a level per app playing. Built per open, so the streams feed runs only while it shows.
import { icon, state, w } from '../lunebar/api.js';
import { service_of } from './source.js';

/**
 * @typedef {import('../lunebar/services/svc.js').AudioService} AudioService
 * @typedef {import('../lunebar/services/svc.js').AudioDevice} AudioDevice
 * @typedef {import('../lunebar/services/svc.js').AudioStream} AudioStream
 * @typedef {import('../lunebar/reactive/signal.js').Signal} Signal
 *
 * @typedef {object} MixerOptions
 * @property {boolean} [streams] the apps' sliders; `true`
 * @property {boolean} [inputs] the microphone's slider and sources; `true`
 * @property {object} [source] a service in place of `svc.audio`
 * @property {boolean} [flat] its sections without a card of their own, for a mixer inside another
 *   section; `false`
 *
 * @typedef {{ id: Signal, name: Signal, available: Signal }} Port a device's port, as `w.each`
 *   hands it over
 *
 * @typedef {{ id: string, kind?: string | null }} PortValue a device's port, as its `ports` hold it
 */

/**
 * The mixer's content.
 *
 * @param {MixerOptions} [options]
 */
export function mixer({ streams = true, inputs = true, source, flat = false } = {}) {
    // A source is any object with the fields the mixer reads, a test's fake included.
    const audio = /** @type {AudioService} */ (
        service_of(/** @type {AudioService | undefined} */ (source), 'audio')
    );
    const unfolded = state(false);
    const parts = [play_on(audio, flat)];
    if (inputs) parts.push(input_section(audio, flat));
    if (streams) parts.push(streams_section(audio, flat));
    const details = () =>
        choices(audio.sinks.get()) ||
        (inputs && audio.source.get() !== null) ||
        (streams && audio.streams.get().length > 0);
    const shown = () => unfolded.get() && details();
    return w.column(
        [
            output_row(
                audio,
                chevron(shown, () => unfolded.set(!unfolded.peek()), details),
            ),
            w.revealer(shown, w.column(parts, { gap: 'md' }), { transition: 'slide_down' }),
        ],
        // GTK spaces the always-built revealer even while its content is folded, so the gap
        // comes and goes with the details, not the rows.
        {
            class: 'mixer',
            gap: () => (shown() ? 'md' : 'none'),
            // Hidden while the audio server doesn't answer, so a section around it collapses.
            visible: audio.available,
        },
    );
}

/**
 * The button that unfolds the details, shown while there are any: its chevron turns down while
 * they show.
 *
 * @param {() => boolean} unfolded whether they show
 * @param {() => void} flip shows or hides them
 * @param {() => boolean} details
 * @param {string} [what] what it unfolds, for its tooltip
 */
export function chevron(unfolded, flip, details, what = 'details') {
    return w.icon_button(() => (unfolded() ? icon.chevron_down : icon.chevron_right), {
        class: { chevron: true, unfolded },
        visible: details,
        tooltip: () => `${unfolded() ? 'Hide' : 'Show'} ${what}`,
        on_click: flip,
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

/**
 * The output's level, and the chevron after it.
 *
 * @param {AudioService} audio
 * @param {import('../lunebar/widgets/runtime/blueprint.js').Children} chevron
 */
function output_row(audio, chevron) {
    const level = w.level(audio.volume, {
        icon: () => icon.volume(audio.volume.get(), audio.muted.get()),
        name: () => device_name(audio.sink.get()) ?? 'No output',
        muted: audio.muted,
        max: max_of(audio),
        hexpand: true,
    });
    return w.row([level, chevron], { class: 'output' });
}

/**
 * @param {AudioService} audio
 * @param {boolean} flat
 */
function play_on(audio, flat) {
    return w.section('Play on', [w.each(audio.sinks, device_row)], {
        flat,
        visible: () => choices(audio.sinks.get()),
    });
}

/**
 * @param {AudioService} audio
 * @param {boolean} flat
 */
function input_section(audio, flat) {
    const level = w.level(audio.mic_volume, {
        icon: () => (audio.mic_muted.get() ? icon.mic_muted : icon.mic),
        name: () => device_name(audio.source.get()) ?? '',
        muted: audio.mic_muted,
        max: max_of(audio),
    });
    const sources = w.show(
        () => choices(audio.sources.get()),
        w.column([w.each(audio.sources, device_row)]),
    );
    return w.section('Input', [level, sources], {
        flat,
        tone: 'info',
        visible: () => audio.source.get() !== null,
    });
}

/**
 * @param {AudioService} audio
 * @param {boolean} flat
 */
function streams_section(audio, flat) {
    const row_of = (/** @type {AudioStream} */ s) => stream_row(s, max_of(audio));
    return w.section('Applications', [w.each(audio.streams, row_of)], {
        flat,
        tone: 'warning',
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

/** How many characters of a device's name show before it's cut with "…". */
const DEVICE_CHARS = 24;

/** The embedded icon for each word a device's icon name, form factor or port type uses. */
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
    microphone: 'mic',
    mic: 'mic',
});

/**
 * The icon for what a device is (headphones, speaker, ...): from its icon name (such as
 * `audio-headphones-bluetooth`), else its form factor, else its active port's type; nothing where
 * none says, as a blank the width of an icon, so the names stay aligned.
 *
 * @param {AudioDevice} device
 */
function kind_icon(device) {
    // A signal's value is untyped; `ports` holds the service's port objects.
    const ports = /** @type {PortValue[]} */ (device.ports.get());
    const active = ports.find((p) => p.id === device.port.get());
    const words = [
        ...String(device.icon?.get() ?? '').split('-'),
        device.form_factor?.get(),
        active?.kind,
    ];
    const name = words.map((word) => KIND_ICONS[String(word)]).find(Boolean);
    return name ? icon[name] : null;
}

/**
 * A sink or source to pick: a radio mark on while it's the default, its name, and what kind of
 * device it is; the current one is the one `selected` state. Its ports under the name when it
 * has several.
 *
 * @param {AudioDevice} device
 */
function device_row(device) {
    return w.item({
        mark: 'radio',
        checked: device.default,
        title: () => device.name.get(),
        // Cut within the mixer's narrow tier; the full name is the tooltip.
        max_chars: DEVICE_CHARS,
        // Hidden without a kind, so the trailing slot collapses and leaves no gap.
        trailing: w.icon(() => kind_icon(device), {
            emphasis: 'muted',
            visible: () => kind_icon(device) !== null,
        }),
        selected: device.default,
        class: 'device',
        expanded: () => device.ports.get().length > 1,
        body: w.row([w.each(device.ports, (/** @type {Port} */ p) => port_button(device, p))], {
            class: 'ports',
            gap: 'sm',
        }),
        on_click: () => device.make_default(),
    });
}

/**
 * One of a device's ports; `w.each` hands a plain item's fields to its row as signals. The port
 * in use is the one `selected` state.
 *
 * @param {AudioDevice} device
 * @param {Port} port
 */
function port_button(device, port) {
    return w.button(w.label(port.name), {
        class: ['port', { selected: () => device.port.get() === port.id.get() }],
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
