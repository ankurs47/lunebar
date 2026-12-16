// Every part in every tone, variant, emphasis and size, for checking a theme or a change to the
// styles at a glance. Each entry on the bar opens a page of the gallery as its dropdown: items and
// levels, data parts, messages, buttons, inputs, chips, states, and the panel shell with its empty
// state. Everything is fake data and local state, so it runs anywhere, headless Sway included.
//
// Run it as a config of its own:
//   lunebar --config examples/gallery
// or copy this folder into ~/.config/lunebar, then in init.js:
//   import { gallery } from './gallery/gallery.js';
//   center: gallery(),
//
// Open a page from a shell with `lunebar msg open gallery_items` (the names are in PAGES).

import { state, w } from 'lunebar';

const TONES = ['neutral', 'accent', 'info', 'success', 'warning', 'danger'];
const VARIANTS = ['plain', 'ghost', 'tinted', 'filled', 'outline'];
const EMPHASES = ['strong', 'normal', 'dim', 'muted', 'faint'];
const SIZES = ['sm', 'md', 'lg'];
const GAPS = /** @type {const} */ (['none', 'xs', 'sm', 'md', 'lg']);

const nothing = () => {};

/** Each page: its dropdown's name, its entry on the bar, and its sections. */
export const PAGES = [
    { name: 'gallery_items', title: 'Items', sections: items_page },
    { name: 'gallery_data', title: 'Data', sections: data_page },
    { name: 'gallery_messages', title: 'Messages', sections: messages_page },
    { name: 'gallery_buttons', title: 'Buttons', sections: buttons_page },
    { name: 'gallery_inputs', title: 'Inputs', sections: inputs_page },
    { name: 'gallery_chips', title: 'Chips', sections: chips_page },
    { name: 'gallery_states', title: 'States', sections: states_page },
    { name: 'gallery_panel', title: 'Panel', sections: panel_page, footer: panel_footer },
];

/** The bar's entries, one per page. */
export function gallery() {
    return PAGES.map((p) =>
        w.row([w.label(p.title)], { name: p.name, dropdown: w.dropdown(() => page(p)) }),
    );
}

/**
 * A page's dropdown content: a panel of its sections, with an empty state while every one is
 * hidden; `footer` adds a pinned footer.
 *
 * @param {{ title: string, sections: () => any[], footer?: () => any }} p
 */
export function page({ title, sections, footer }) {
    return w.panel({
        class: 'gallery',
        title,
        subtitle: 'Gallery',
        width: 'lg',
        body: sections(),
        footer: footer?.(),
        empty: {
            icon: 'edit-find-symbolic',
            title: 'Nothing here',
            note: 'Every section is hidden',
        },
    });
}

/** The panel page's rows: a flat section and a card, both hidden once the rows are cleared. */
const devices = state(['Keyboard', 'Mouse']);

function panel_page() {
    const row = (name) => w.item({ icon: 'input-keyboard-symbolic', title: name });
    return [
        w.section('Flat', [w.each(devices, row)], { flat: true }),
        w.section('Card', [w.each(devices, row)]),
    ];
}

/** Clears the panel page's rows, showing its empty state, or brings them back. */
function panel_footer() {
    return w.button(() => (devices.get().length ? 'Clear' : 'Restore'), {
        variant: 'tinted',
        on_click: () => devices.set(devices.peek().length ? [] : ['Keyboard', 'Mouse']),
    });
}

/**
 * A config with the gallery in the middle of a bar, for `lunebar --config examples/gallery`.
 *
 * @type {import('lunebar').Config}
 */
export const config = { bars: { main: { position: 'top', height: 34, center: gallery() } } };

/** A labeled row of cells: the caption first, dimmed, then the cells. */
function line(caption, cells) {
    return w.row([w.label(caption, { emphasis: 'dim', xalign: 0, min_width: 70 }), ...cells], {
        gap: 'md',
    });
}

/** A section with a line per tone, its cells made by `cells(tone)`. */
function by_tone(title, cells) {
    return w.section(
        title,
        TONES.map((tone) => line(tone, cells(tone))),
    );
}

function items_page() {
    return [
        w.section('Items', [
            w.item({ icon: 'network-wireless-symbolic', title: 'Plain', subtitle: 'No action' }),
            w.item({ icon: 'network-wireless-symbolic', title: 'Clickable', on_click: nothing }),
            w.item({ mark: 'check', checked: true, title: 'Checked', on_click: nothing }),
            w.item({ mark: 'check', checked: false, title: 'Unchecked', on_click: nothing }),
            w.item({ mark: 'radio', checked: true, title: 'Radio on', on_click: nothing }),
            w.item({ mark: 'radio', checked: false, title: 'Radio off', on_click: nothing }),
            w.item({
                icon: 'network-vpn-symbolic',
                title: 'Error',
                error: 'The connection failed to start',
                trailing: w.switch(state(false)),
            }),
            w.item({
                icon: 'user-trash-symbolic',
                title: 'Confirm',
                subtitle: 'Click twice',
                confirm: 'Click again to forget',
                on_click: nothing,
            }),
            w.item({
                icon: 'system-lock-screen-symbolic',
                title: 'Trailing caption and button',
                trailing: [
                    w.label('Super+L', { class: 'detail' }),
                    w.icon_button('view-more-symbolic', { tooltip: 'More', on_click: nothing }),
                ],
            }),
            w.item({
                title: 'A long title cut past its max_chars, the full text in its tooltip',
                max_chars: 24,
            }),
            w.item({
                title: 'Expanded',
                expanded: true,
                body: w.label('The revealed body', { xalign: 0 }),
                on_click: nothing,
            }),
            w.item({ title: 'Trailing', trailing: w.switch(state(true)), on_click: nothing }),
        ]),
        w.section(
            'Items by tone',
            TONES.map((tone) =>
                w.item({
                    icon: 'dialog-information-symbolic',
                    title: tone,
                    tone,
                    on_click: nothing,
                }),
            ),
        ),
        w.section('Levels', [
            w.level(state(60), {
                icon: 'audio-volume-high-symbolic',
                name: 'Speakers',
                subtitle: 'Built-in',
                muted: state(false),
            }),
            w.level(state(35), {
                icon: 'audio-volume-muted-symbolic',
                name: 'Muted',
                muted: state(true),
            }),
            w.level(state(140), { icon: 'audio-volume-high-symbolic', name: 'Boosted', max: 150 }),
        ]),
    ];
}

function data_page() {
    return [
        w.section('Stats', [
            w.stat('CPU', '42%', { detail: '8 cores', progress: 42 }),
            w.stat('Memory', '11.2 GiB', {
                note: 'of 16 GiB',
                progress: 80,
                marks: { warning: 70, critical: 90 },
            }),
            w.stat('Load', '1.8', { chart: [1, 3, 2, 4, 3, 5, 4, 2], chart_kind: 'area' }),
            w.stat('Disk', '58%', { compact: true, progress: 58 }),
        ]),
        w.section('Gauges', [
            w.gauge(62, { caption: 'Battery' }),
            w.gauge(35, { low: 'Empty', high: 'Full' }),
        ]),
        w.section('Ranked', [
            w.ranked('firefox', 42, { max: 60 }),
            w.ranked('code', 18, { max: 60 }),
        ]),
        w.section('Choices', [
            w.choices(state('balanced'), ['power-saver', 'balanced', 'performance'], {
                names: { 'power-saver': 'Saver' },
            }),
        ]),
        w.section('Facts', [
            w.facts([
                ['Link', '1 Gbit/s'],
                ['Address', '192.168.1.20'],
                ['Gateway', '192.168.1.1'],
            ]),
        ]),
        w.section(
            'Gaps',
            GAPS.map((gap) =>
                line(gap, [
                    w.row(
                        ['a', 'b', 'c'].map((t) => w.chip(t)),
                        { gap },
                    ),
                ]),
            ),
        ),
        w.section('Empty', [
            w.empty('network-offline-symbolic', 'Offline', {
                note: 'No network is connected',
                action: w.button('Retry', { on_click: nothing }),
            }),
        ]),
    ];
}

function messages_page() {
    const actions = [
        { key: 'reply', label: 'Reply', run: nothing },
        { key: 'open', label: 'Open', run: nothing },
    ];
    return [
        w.section('Messages', [
            w.message({ title: 'Plain', body: 'No actions, no click' }),
            w.message({
                icon: 'mail-unread-symbolic',
                title: 'Clickable, with actions',
                body: 'The body wraps when it is long enough to need a second line here.',
                time: '5 min ago',
                source: 'Mail',
                actions,
                dismiss: nothing,
                on_click: nothing,
            }),
            ...['info', 'warning', 'danger'].map((tone) =>
                w.message({ title: tone, body: 'Its urgency as a tone', tone, dismiss: nothing }),
            ),
        ]),
        w.section('Empty', [
            w.empty('notifications-disabled-symbolic', 'No notifications', {
                note: 'New ones show here',
            }),
        ]),
        w.section(
            'Banners',
            TONES.map((tone) => w.banner(`Banner, ${tone}`, { tone })),
        ),
    ];
}

function buttons_page() {
    return [
        ...SIZES.map((size) =>
            by_tone(`Size ${size}`, (tone) =>
                VARIANTS.map((variant) =>
                    w.button(variant, { tone, variant, size, on_click: nothing }),
                ),
            ),
        ),
        by_tone('By emphasis', (tone) =>
            EMPHASES.map((emphasis) => w.button(emphasis, { tone, emphasis, on_click: nothing })),
        ),
        ...SIZES.map((size) =>
            by_tone(`Icon buttons, size ${size}`, (tone) =>
                VARIANTS.map((variant) =>
                    w.icon_button('starred-symbolic', {
                        tone,
                        variant,
                        size,
                        tooltip: variant,
                        on_click: nothing,
                    }),
                ),
            ),
        ),
        w.section('Confirm', [
            line('click twice', [
                w.button('Close all', { confirm: true, on_click: nothing }),
                w.icon_button('user-trash-symbolic', {
                    tone: 'danger',
                    tooltip: 'Forget',
                    confirm: 'Click again to forget',
                    on_click: nothing,
                }),
            ]),
        ]),
    ];
}

function inputs_page() {
    return [
        w.section('Switches', [
            line('off, on', [w.switch(state(false)), w.switch(state(true))]),
            ...TONES.map((tone) => line(tone, [w.switch(state(true), { tone })])),
        ]),
        by_tone('Sliders', (tone) => [w.slider(state(60), { tone, hexpand: true })]),
        // No `valign`: the gallery shows the parts' own layout, a stretched bar included.
        by_tone('Progress', (tone) => [w.progress(60, { tone, hexpand: true })]),
        w.section(
            'Progress marks',
            [40, 80, 95].map((v) =>
                line(String(v), [
                    w.progress(v, { marks: { warning: 70, critical: 90 }, hexpand: true }),
                ]),
            ),
        ),
    ];
}

function chips_page() {
    return [
        ...SIZES.map((size) =>
            by_tone(`Size ${size}`, (tone) =>
                VARIANTS.map((variant) => w.chip(variant, { tone, variant, size })),
            ),
        ),
        by_tone('By emphasis', (tone) =>
            EMPHASES.map((emphasis) => w.chip(emphasis, { tone, emphasis })),
        ),
        by_tone('Clickable, with an icon', (tone) =>
            VARIANTS.map((variant) =>
                w.chip(variant, { icon: 'starred-symbolic', tone, variant, on_click: nothing }),
            ),
        ),
    ];
}

function states_page() {
    // A button with no variant first: a variant's rules come after the states' in base.css, so
    // only it shows a state's own look.
    const buttons = (caption, options) =>
        line(caption, [
            w.button('default', { on_click: nothing, ...options }),
            ...VARIANTS.map((variant) =>
                w.button(variant, { variant, on_click: nothing, ...options }),
            ),
        ]);
    return [
        w.section('Buttons', [
            buttons('normal', {}),
            buttons('selected', { class: 'selected' }),
            buttons('disabled', { sensitive: false }),
            buttons('armed', { class: 'armed' }),
            buttons('error', { class: 'error' }),
        ]),
        w.section('Items', [
            w.item({ title: 'Selected', subtitle: 'Connected', selected: true, on_click: nothing }),
            w.item({ title: 'Disabled', sensitive: false, on_click: nothing }),
            w.item({ title: 'Armed', subtitle: 'Click again', class: 'armed', on_click: nothing }),
            w.item({ title: 'Error', error: 'Wrong password', on_click: nothing }),
            w.item({ title: 'Loading', subtitle: 'Connecting…', busy: true, on_click: nothing }),
        ]),
        w.section('Inputs disabled', [
            line('switch', [
                w.switch(state(false), { sensitive: false }),
                w.switch(state(true), { sensitive: false }),
            ]),
            line('slider', [w.slider(state(40), { sensitive: false, hexpand: true })]),
        ]),
        w.section('Loading', [
            line('spinner', [w.spinner(true)]),
            w.empty('network-wireless-symbolic', 'Scanning', { loading: true }),
        ]),
    ];
}
