// The first built-ins (builtins.md): w.clock and w.workspaces, built into a bar on DP-1 over the
// fake compositor. Needs a display, so it skips (exit 77) without one; run it in headless Sway.
import { host } from 'lunebar:/lunebar/core/host.js';
import { assert_eq, needs_display, run, settle, test, thrown } from '../harness.js';

needs_display();

/**
 * @param {string} id
 * @param {string | null} output
 * @param {Record<string, unknown>} [fields]
 */
const ws = (id, output, fields = {}) => ({ id, index: Number(id), output, ...fields });

/** @param {Record<string, unknown>[]} workspaces */
const send = (workspaces) => host.fake_service('compositor', { caps: ['workspaces'], workspaces });

// Before importing the JS layer, which reads bar.caps once.
send([
    ws('1', 'DP-1', { active: true, focused: true }),
    ws('2', 'DP-1', { name: 'web', urgent: true }),
    ws('3', 'HDMI-A-1', { active: true }),
]);
const { dropdowns, state, svc, w } = await import('lunebar');
const { bar_specs, build_content } = await import('lunebar:/lunebar/runtime/bars.js');
const { has_seconds } = await import('lunebar:/builtins/clock.js');
const { step } = await import('lunebar:/builtins/windows/workspaces.js');

const {
    all_texts: texts,
    assert_frees,
    has,
    on_bar: build,
    opened,
    output,
    with_class,
} = await import('../tree.js');

/** @typedef {import('../tree.js').Tree} Tree */

/** The buttons of a workspaces widget. @param {Tree} t */
const buttons = (t) => t.children.filter((c) => c.type === 'GtkButton');

test('the clock shows the time in its format, with its type and name as classes', () => {
    const clock = build(w.clock({ format: 'year %Y', timezone: 'UTC' }))();
    // A box holds the label, which can't resize the calendar it anchors.
    assert_eq(clock.children[0].text, host.format_time('year %Y', host.real_us(), 'UTC'));
    assert_eq([has(clock, 'clock'), has(clock, 'module')], [true, true]);
    const named = build(w.clock({ name: 'utc_clock' }))();
    assert_eq([has(named, 'clock'), has(named, 'utc_clock')], [true, true]);
});

test('a time zone that isn’t one, or a format that isn’t a string, is an error', () => {
    assert_eq(
        thrown(() => w.clock({ timezone: 'Mars/Olympus' })).message.includes(
            "w.clock: 'timezone': expected an IANA time zone",
        ),
        true,
    );
    assert_eq(
        thrown(() => w.clock({ format: /** @type {any} */ (null) })).message,
        "w.clock: 'format': expected a strftime format string, got null",
    );
});

test('a defined widget whose render returns null builds nothing at all', () => {
    const missing = w.define('missing', { options: {}, render: () => null });
    const [spec] = bar_specs({ main: { center: [missing(), 'after'] } });
    const { widget } = build_content(spec, output);
    const center = host.inspect(widget.id).children[1];
    assert_eq(texts(center), ['after']);
    assert_eq(center.children.length, 1);
});

test('the clock: common props replace its own, class adds, an unknown option suggests', () => {
    // No calendar: a second dropdown named 'clock' on the bar would be an error.
    const clock = build(w.clock({ hexpand: true, class: 'big', calendar: false }))();
    assert_eq([clock.hexpand, has(clock, 'clock'), has(clock, 'big')], [true, true, true]);
    assert_eq(
        thrown(() => w.clock(/** @type {any} */ ({ formt: '%H' }))).message,
        "w.clock: 'formt' is not an option (did you mean 'format'?)",
    );
});

test('freeing a clock frees its tick', async () => {
    await assert_frees(() => w.clock({ format: '%T', name: 'freed_clock' }));
});

/** The weeks the current month occupies, Monday-first, as the calendar shows them. */
function weeks_of_month() {
    const [year, month] = host.format_time('%Y %-m', host.real_us(), 'UTC').split(' ').map(Number);
    const first = Date.UTC(year, month - 1, 1) / 86_400_000;
    const weekday = ((new Date(Date.UTC(year, month - 1, 1)).getUTCDay() + 6) % 7) + 1;
    const start = first - ((weekday - 1 + 7) % 7);
    const days = new Date(Date.UTC(year, month, 0)).getUTCDate();
    return Math.ceil((days + (first - start)) / 7);
}

test('the calendar: today over the month; the arrows and Today move it, rebuilding no cell', async () => {
    const options = { timezone: 'UTC', first_weekday: 1 };
    const view = opened(() => dropdowns.calendar(options)).tree;
    const month = () => with_class(view(), 'month')[0].text;
    const today_shown = () => with_class(view(), 'go_today')[0].visible;
    assert_eq(
        texts(with_class(view(), 'header')[0]).at(-1),
        `Week ${host.format_time('%V', host.real_us(), 'UTC')}`,
    );
    assert_eq(today_shown(), false, 'no Today on this month');
    const days = () => with_class(view(), 'day');
    const todays = () => days().filter((d) => has(d, 'today'));
    const this_month = month();
    assert_eq(this_month, host.format_time('%B %Y', host.real_us(), 'UTC'));
    const weeks = weeks_of_month();
    assert_eq([days().length, with_class(view(), 'week').length], [weeks * 7, weeks]);
    assert_eq(todays().length, 1);
    const cells = ['corner', 'weekday', 'week', 'day'].flatMap((c) => with_class(view(), c));
    assert_eq(
        [...new Set(cells.map((c) => c.type))],
        ['GtkLabel'],
        'cells are labels, not buttons',
    );
    // The month starts its row, so "Today" appearing after it can't move it.
    const [bar] = with_class(view(), 'month_bar');
    assert_eq([has(bar.children[0], 'month'), bar.children[0].xalign], [true, 0]);
    const ids = days().map((d) => d.id);
    const click = (/** @type {string} */ c) =>
        host.emit(Number(with_class(view(), c)[0].id), 'clicked', null);
    click('next');
    await settle();
    assert_eq([month() !== this_month, todays().length, today_shown()], [true, 0, true]);
    assert_eq(
        days().map((d) => d.id),
        ids,
        'the same cells',
    );
    click('go_today');
    await settle();
    assert_eq([month(), todays().length], [this_month, 1]);
});

test('freeing the calendar frees its tick and cells', async () => {
    await assert_frees(() => dropdowns.calendar({ first_weekday: 7 }));
});

test('the clock ticks on seconds only when the format shows them', () => {
    assert_eq(['%H:%M', '%T', '%-S', '%r', '%c', '100%%S'].map(has_seconds), [
        false,
        true,
        true,
        true,
        true,
        false,
    ]);
});

test('workspaces: this output’s, labelled by name else index, state as classes', () => {
    const widget = build(w.workspaces())();
    assert_eq(has(widget, 'workspaces'), true);
    const [one, two] = buttons(widget);
    assert_eq(buttons(widget).length, 2);
    assert_eq(texts(widget), ['1', 'web']);
    assert_eq([has(one, 'workspace'), has(two, 'workspace')], [true, true]);
    assert_eq([has(one, 'selected'), has(one, 'focused'), has(one, 'urgent')], [true, true, false]);
    assert_eq([has(two, 'selected'), has(two, 'urgent')], [false, true]);
    // The active one speaks up, the urgent one stays danger; the rest read dim.
    assert_eq([has(one, 'emphasis-dim'), has(two, 'emphasis-dim')], [false, false]);
});

test('a plain workspace reads dim; the active and urgent ones speak up', async () => {
    send([
        ws('1', 'DP-1', { active: true, focused: true }),
        ws('2', 'DP-1'),
        ws('3', 'DP-1', { urgent: true }),
    ]);
    await settle();
    const widget = build(w.workspaces());
    const [one, two, three] = buttons(widget());
    assert_eq(
        [has(one, 'emphasis-dim'), has(two, 'emphasis-dim'), has(three, 'emphasis-dim')],
        [false, true, false],
    );
});

test('workspaces follow snapshots; one with no output shows on every bar', async () => {
    const widget = build(w.workspaces());
    send([ws('2', 'DP-1', { name: 'mail', active: true }), ws('4', null), ws('3', 'HDMI-A-1')]);
    await settle();
    assert_eq(texts(widget()), ['mail', '4']);
    assert_eq(has(buttons(widget())[0], 'selected'), true);
});

test('output: all, and format given the live workspace', async () => {
    send([ws('1', 'DP-1'), ws('3', 'HDMI-A-1', { name: 'x' })]);
    await settle();
    const widget = build(
        w.workspaces({
            output: 'all',
            format: (/** @type {Record<string, any>} */ ws) =>
                `${ws.index.get()}:${ws.name.get() ?? '-'}`,
        }),
    );
    assert_eq(texts(widget()), ['1:-', '3:x']);
    send([ws('1', 'DP-1', { name: 'y' }), ws('3', 'HDMI-A-1', { name: 'x' })]);
    await settle();
    assert_eq(texts(widget()), ['1:y', '3:x']);
});

test('switching workspace moves .selected and .focused', async () => {
    send([ws('1', 'DP-1', { active: true, focused: true }), ws('2', 'DP-1')]);
    await settle();
    const widget = build(w.workspaces());
    send([ws('1', 'DP-1'), ws('2', 'DP-1', { active: true, focused: true })]);
    await settle();
    const [one, two] = buttons(widget());
    assert_eq(
        [has(one, 'selected'), has(two, 'selected'), has(two, 'focused')],
        [false, true, true],
    );
});

test('freeing workspaces frees what each button made', async () => {
    await assert_frees(() => w.workspaces({ apps: true }));
});

test('scrolling steps to the next or previous workspace, stopping at the ends', async () => {
    send([ws('1', 'DP-1'), ws('2', 'DP-1', { active: true }), ws('3', 'DP-1')]);
    await settle();
    const list = svc.compositor.workspaces.get();
    host.service_requests('compositor');
    for (const dir of ['down', 'up', 'right', 'left']) step(list, dir);
    assert_eq(host.service_requests('compositor'), [
        'FocusWorkspace("3")',
        'FocusWorkspace("1")',
        'FocusWorkspace("3")',
        'FocusWorkspace("1")',
    ]);
    send([ws('1', 'DP-1', { active: true }), ws('2', 'DP-1')]);
    await settle();
    step(svc.compositor.workspaces.get(), 'up');
    assert_eq(host.service_requests('compositor'), []);
});

// A custom service's live item: not a plain object, so `w.each` passes it as it is.
class Live {}

test('source: any object with a workspaces signal of live items', () => {
    const item = (/** @type {string} */ id, /** @type {boolean} */ active) =>
        Object.assign(new Live(), {
            id,
            index: state(Number(id)),
            name: state(null),
            output: state('DP-1'),
            active: state(active),
            focused: state(false),
            urgent: state(false),
            focus: () => {},
        });
    const source = { workspaces: state([item('7', true), item('8', false)]) };
    const widget = build(w.workspaces({ source }))();
    assert_eq(texts(widget), ['7', '8']);
    assert_eq(has(buttons(widget)[0], 'selected'), true);
});

test('an empty workspace reads faint, not dim; tooltips say the windows and the click', () => {
    const item = (/** @type {string} */ id, /** @type {boolean} */ active) =>
        Object.assign(new Live(), {
            id,
            index: state(Number(id)),
            name: state(null),
            output: state('DP-1'),
            active: state(active),
            focused: state(false),
            urgent: state(false),
            focus: () => {},
        });
    const win = { workspace: state('8'), app_id: state('foot') };
    const source = {
        workspaces: state([item('7', true), item('8', false), item('9', false)]),
        windows: state([win]),
    };
    const [seven, eight, nine] = buttons(build(w.workspaces({ source }))());
    assert_eq(
        [has(nine, 'empty'), has(nine, 'emphasis-faint'), has(nine, 'emphasis-dim')],
        [true, true, false],
    );
    assert_eq([has(eight, 'emphasis-dim'), has(seven, 'emphasis-faint')], [true, false]);
    assert_eq(seven.tooltip, 'Workspace 7 · no windows');
    assert_eq(eight.tooltip, 'Workspace 8 · 1 window\nClick to go there');
    const blank = buttons(build(w.workspaces({ source, format: () => null }))())[1];
    assert_eq(
        blank.tooltip,
        'Workspace 8 · 1 window\nClick to go there',
        'a format giving nothing',
    );
});

await run();
