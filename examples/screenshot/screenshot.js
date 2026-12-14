// A screenshot button for Sway: grab an area, the focused screen or window, or draw on an area,
// optionally after a delay. Shots go to `folder` (Pictures/Screenshots by default) and the
// clipboard. Needs grim, slurp, wl-copy and, to draw, satty.
//
// Copy this folder into ~/.config/lunebar, then in init.js:
//   import { screenshot } from './screenshot/screenshot.js';
//   right: [screenshot()],

import { action, check, dropdown, exec, format, sleep, spawn, state, svc, w } from 'lunebar';

// jq, run by Lunebar on swaymsg's output: the focused window's rectangle as grim's geometry.
const FOCUSED = String.raw`first(.. | select(.focused? == true)).rect | "\(.x),\(.y) \(.width)x\(.height)"`;

// slurp waits for a drag, so it gets longer than exec's 10 s; Esc makes it fail.
const pick_area = () =>
    exec(['slurp'], { check: false, timeout: '5m' }).then((r) =>
        r.status === 0 ? ['-g', r.stdout] : null,
    );

// grim's arguments for each mode.
const WHERE = {
    area: pick_area,
    annotate: pick_area,
    screen: () => ['-o', svc.compositor.focused_workspace.get()?.output.get() ?? ''],
    window: () =>
        exec.json(['swaymsg', '-t', 'get_tree'], { pick: FOCUSED }).then((g) => ['-g', g]),
};

// Each mode's tile: what it does, its icon and its tone (the icon's hue, the mode's meaning).
const TILES = [
    ['area', 'Area', 'edit-select-all-symbolic', 'accent'],
    ['screen', 'Screen', 'video-display-symbolic', 'info'],
    ['window', 'Window', 'focus-windows-symbolic', 'success'],
    ['annotate', 'Annotate', 'document-edit-symbolic', 'warning'],
];
const DELAYED = ['screen', 'window'];

// A new shot's path in `folder`, making the folder.
function* new_file(folder) {
    const dir = folder ?? `${(yield exec(['xdg-user-dir', 'PICTURES'])).stdout}/Screenshots`;
    yield exec(['mkdir', '-p', dir]);
    return `${dir}/Screenshot from ${format.time(Date.now(), '%Y-%m-%d %H-%M-%S')}.png`;
}

export const screenshot = w.define('screenshot', {
    options: { folder: check.string },
    fixed: ['folder'],
    render(_, { folder }) {
        const delay = state('0');
        // Made here, not in the dropdown, so a shot outlives the dropdown closing.
        const shoot = action(function* (mode) {
            dropdown.close();
            yield sleep(Math.max(0.25, Number(delay.get()))); // let the dropdown fade
            const where = yield WHERE[mode]();
            if (!where) return;
            const file = yield* new_file(folder);
            yield exec(['grim', ...where, file]);
            // Detached: satty stays open, and wl-copy stays to serve the clipboard.
            if (mode === 'annotate')
                spawn(['satty', '--filename', file, '--output-filename', file]);
            else spawn(['sh', '-c', 'wl-copy <"$0"', file]);
        });

        // A tile is a control: an icon in its mode's tone over the mode's name, the one hover.
        const tiles = TILES.map(([mode, name, glyph, tone]) =>
            w.button(
                w.column([w.icon(glyph, { tone, size: 'md' }), w.caption(name)], { spacing: 6 }),
                {
                    class: ['tile', mode],
                    sensitive: () =>
                        shoot.running.get() || delay.get() === '0' || DELAYED.includes(mode),
                    // While a shot runs, a click cancels it, killing a slurp still waiting.
                    on_click: () => (shoot.running.get() ? shoot.cancel() : shoot(mode)),
                },
            ),
        );
        const delays = w.choices(delay, ['0', '3', '5', '10'], {
            names: (d) => (d === '0' ? 'Off' : `${d}s`),
        });

        return w.icon('camera-photo-symbolic', {
            tooltip: () => (shoot.running.get() ? 'Taking a screenshot' : 'Screenshot'),
            class: { busy: shoot.running },
            tone: () => (shoot.running.get() ? 'warning' : null),
            dropdown: w.column(
                [
                    w.header('Screenshot', {
                        subtitle: () =>
                            shoot.running.get() ? 'Click a tile to cancel' : 'Saved and copied',
                        icon: 'camera-photo-symbolic',
                    }),
                    w.section('Capture', [
                        w.row(tiles, { class: 'tiles', homogeneous: true, spacing: 4 }),
                    ]),
                    w.section('Delay · screen and window', [delays]),
                ],
                { class: 'screenshot_actions', min_width: 320 },
            ),
        });
    },
});
