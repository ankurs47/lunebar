// What the built-ins' dropdown parts share: a section with its caption, an error line, a failed
// network call's reason as a row shows it, and the volume and microphone icons.
import { icon } from '../icons/icon.js';
import { message_of } from '../report.js';
import { column } from '../widgets/box.js';
import { label } from '../widgets/label.js';

/**
 * @typedef {{ source?: import('../svc.js').NetworkService }} PartOptions `source`: a service in
 *   place of `svc.network`
 *
 * @typedef {import('../svc.js').AudioService} AudioService
 */

/**
 * One part: its caption over its rows.
 *
 * @param {string} name
 * @param {string} classes `'network_section vpns'`
 * @param {() => boolean} visible
 * @param {unknown[]} rows
 */
export function section(name, classes, visible, rows) {
    return column([caption(name), ...rows], { class: classes, visible });
}

/** @param {string} text */
export function caption(text) {
    return label(text, { class: 'caption', xalign: 0 });
}

/** @param {() => string} text */
export function error_label(text) {
    return label(text, { class: 'error', xalign: 0, wrap: true, visible: () => text() !== '' });
}

/**
 * A rejected call's reason: "network: join: needs a password" → "needs a password".
 *
 * @param {unknown} e
 */
export function reason(e) {
    return message_of(e).replace(/^network: \w+: /, '');
}

/** @param {string} text */
export function capitalised(text) {
    return text.charAt(0).toUpperCase() + text.slice(1);
}

/**
 * The output's icon, by its volume and whether it's muted.
 *
 * @param {AudioService} audio
 */
export function volume_icon(audio) {
    return () => icon.volume(audio.volume.get(), audio.muted.get());
}

/**
 * The microphone's icon, crossed out while muted.
 *
 * @param {AudioService} audio
 */
export function mic_icon(audio) {
    return () => (audio.mic_muted.get() ? icon.mic_muted : icon.mic);
}
