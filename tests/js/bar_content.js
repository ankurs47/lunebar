// A bar's content built per output (#122): sections in a centre box, `.module` on their children,
// components given the mount's context, and everything owned until the content goes. Needs a
// display, so it skips (exit 77) without one; CI runs it in headless Sway (suite `gtk`).
import Gtk from 'gi://Gtk?version=4.0';
import Lunebar from 'gi://Lunebar';
import { bar_specs } from 'resource:///dev/lunebar/js/lunebar/bars.js';
import { on_cleanup, state, w } from 'lunebar';
import System from 'system';
import { assert_eq, run, settle, test } from './harness.js';

if (!Gtk.init_check()) System.exit(77);

const output = new Lunebar.Output({ connector: 'DP-1' });

/** @param {Gtk.Widget} widget */
function children(widget) {
    const out = [];
    for (let c = widget.get_first_child(); c; c = c.get_next_sibling()) out.push(c);
    return out;
}

/** @param {Gtk.Widget} widget */
function text(widget) {
    return /** @type {Gtk.Label} */ (widget).get_text();
}

/** @param {object} options one bar's config */
function build(options) {
    const [spec] = bar_specs({ main: options });
    return /** @type {Gtk.CenterBox} */ (spec.build(output));
}

test('sections are the centre box’s boxes, their children modules', () => {
    const box = build({ left: ['a', w.label('b')], center: ['c'] });
    const [left, center, right] = [box.start_widget, box.center_widget, box.end_widget];
    assert_eq(
        JSON.stringify([left, center, right].map((s) => s.get_css_classes())),
        '[["left"],["center"],["right"]]',
    );
    assert_eq(children(left).map(text).join(), 'a,b');
    assert_eq(
        children(left).every((c) => c.has_css_class('module')),
        true,
    );
    assert_eq(children(right).length, 0);
});

test('components get the output and the bar’s name', () => {
    const box = build({ center: [({ output, bar }) => `${bar} on ${output.connector}`] });
    assert_eq(text(children(box.center_widget)[0]), 'main on DP-1');
});

test('dynamic children become modules when they appear', async () => {
    const shown = state(false);
    const box = build({ right: [w.show(shown, 'late')] });
    assert_eq(children(box.end_widget).length, 0);
    shown.set(true);
    await settle();
    const [late] = children(box.end_widget);
    assert_eq(text(late), 'late');
    assert_eq(late.has_css_class('module'), true);
});

test('a group’s children are modules, and the group isn’t', () => {
    const box = build({ left: [w.group(['a', w.label('b')], { spacing: 6, class: 'pill' }), 'c'] });
    const [group, c] = children(box.start_widget);
    assert_eq(group.has_css_class('group'), true);
    assert_eq(group.has_css_class('pill'), true);
    assert_eq(group.has_css_class('module'), false);
    assert_eq(/** @type {Gtk.Box} */ (group).get_spacing(), 6);
    assert_eq(children(group).map(text).join(), 'a,b');
    assert_eq(
        children(group).every((x) => x.has_css_class('module')),
        true,
    );
    assert_eq(c.has_css_class('module'), true);
});

test('a group hides while none of its children is visible', async () => {
    const a = state(true);
    const b = state(false);
    const items = state(['x']);
    const box = build({
        left: [
            w.group([w.label('a', { visible: a }), w.label('b', { visible: b })]),
            w.group([w.each(items, (i) => w.label(i))]),
        ],
    });
    const [group, listed] = children(box.start_widget);
    assert_eq(group.get_visible(), true);
    a.set(false);
    await settle();
    assert_eq(group.get_visible(), false);
    b.set(true);
    await settle();
    assert_eq(group.get_visible(), true);

    assert_eq(listed.get_visible(), true);
    items.set([]);
    await settle();
    assert_eq(listed.get_visible(), false);
    items.set(['y']);
    await settle();
    assert_eq(listed.get_visible(), true);
});

test('a group’s visible prop hides it whatever its children', async () => {
    const wanted = state(false);
    const box = build({ left: [w.group(['a'], { visible: wanted })] });
    const [group] = children(box.start_widget);
    assert_eq(group.get_visible(), false);
    wanted.set(true);
    await settle();
    assert_eq(group.get_visible(), true);
});

test('each output gets its own widgets, freed with the content', async () => {
    const [spec] = bar_specs({
        main: {
            center: [
                () => {
                    on_cleanup(() => cleaned++);
                    return 'x';
                },
            ],
        },
    });
    let cleaned = 0;
    const a = /** @type {Gtk.CenterBox} */ (spec.build(output));
    const b = /** @type {Gtk.CenterBox} */ (spec.build(new Lunebar.Output({ connector: 'DP-2' })));
    assert_eq(a.center_widget === b.center_widget, false);
    // A discarded bar window, which no JS holds, is disposed and unparents its child; these windows
    // are held here, so the test unparents directly.
    const first = new Gtk.Window({ child: a });
    const second = new Gtk.Window({ child: b });
    first.set_child(null);
    await settle();
    assert_eq(cleaned, 1, 'the removed bar’s owner only');
    second.set_child(null);
    assert_eq(cleaned, 2);
    first.destroy();
    second.destroy();
});

await run();
