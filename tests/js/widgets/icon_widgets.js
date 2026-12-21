// `w.icon` showing each kind of icon (icons.md, #92). Needs a display, so it skips (exit 77)
// without one; run it in headless Sway: `tools/bench/run.sh cargo test --test js`.
import { host } from 'lunebar:/lunebar/core/host.js';
import { current_owner, Owner } from 'lunebar:/lunebar/reactive/owner.js';
import { build, Mount } from 'lunebar:/lunebar/widgets/runtime/mount.js';
import { icon, state, w } from 'lunebar';
import { assert_eq, needs_display, run, settle, test } from '../harness.js';

needs_display();

/**
 * @param {any} child
 * @returns {import('lunebar:/lunebar/widgets/runtime/widget.js').Widget}
 */
function mount(child) {
    return build(child, new Mount({ owner: new Owner(current_owner()) }));
}

/** @param {any} v anything, so the tests can give a bad one */
const shown = (v) => host.icon_shown(mount(w.icon(v)).id);

const viewer_icon = `${host.temp_dir()}/viewer.svg`;
host.write_file(viewer_icon, '<svg xmlns="http://www.w3.org/2000/svg"/>');
host.fake_apps([
    { id: 'org.example.Viewer', name: 'Viewer', icon: viewer_icon },
    { id: 'org.example.Gone', name: 'Gone', icon: '/nonexistent/gone.png' },
    { id: 'org.example.Blank', name: 'Blank' },
]);

test('a named icon shows the embedded SVG, which the icon theme has', () => {
    assert_eq(shown(icon.cpu), { kind: 'icon_name', value: 'lunebar-cpu-symbolic' });
    assert_eq(host.icon_theme_has('lunebar-cpu-symbolic'), true);
});

test('an icon reference as a child is an icon', () => {
    const tree = /** @type {{ children: { type: string }[] }} */ (
        host.inspect(mount(w.row([icon.cpu, 'x'])).id)
    );
    assert_eq(
        tree.children.map((c) => c.type),
        ['GtkImage', 'GtkLabel'],
    );
});

test('a theme name, a path and nothing', () => {
    assert_eq(shown('go-next-symbolic'), { kind: 'icon_name', value: 'go-next-symbolic' });
    assert_eq(shown('/tmp/x.svg'), { kind: 'file', value: '/tmp/x.svg' });
    assert_eq(shown(null), { kind: 'empty', value: null });
});

test('a glyph draws in the image, if a Nerd Font has it', () => {
    // Whether one is installed varies, so the host is asked directly for the drawing.
    const image = mount(w.icon(null));
    host.show_icon(image.id, 'glyph', 0xf408);
    assert_eq(host.icon_shown(image.id), { kind: 'glyph', value: 'LunebarGlyph' });
    const github = icon.glyph(0xf408, 'go-next-symbolic');
    const expected = host.glyph_covered(0xf408)
        ? { kind: 'glyph', value: 'LunebarGlyph' }
        : { kind: 'icon_name', value: 'go-next-symbolic' };
    assert_eq(shown(github), expected);
});

test('an app shows its entry icon, else the generic one', () => {
    assert_eq(shown(icon.app('viewer')), { kind: 'file', value: viewer_icon });
    assert_eq(shown(icon.app('gone')), {
        kind: 'icon_name',
        value: 'lunebar-app_generic-symbolic',
    });
    assert_eq(shown(icon.app('blank')), {
        kind: 'icon_name',
        value: 'lunebar-app_generic-symbolic',
    });
    assert_eq(shown(icon.app('')), { kind: 'icon_name', value: 'lunebar-app_generic-symbolic' });
});

test('a reactive icon follows its signal', async () => {
    const level = state(10);
    const image = mount(w.icon(() => icon.volume(level.get())));
    assert_eq(host.icon_shown(image.id)?.value, 'lunebar-volume_low-symbolic');
    level.set(90);
    await settle();
    assert_eq(host.icon_shown(image.id)?.value, 'lunebar-volume_high-symbolic');
});

await run();
