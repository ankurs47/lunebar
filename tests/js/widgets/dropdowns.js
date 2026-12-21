// Dropdown logic that needs no display (dropdowns.md): one open at a time, opening by name and
// output, `current`, `w.dropdown`'s options, and placement. The popovers themselves are tested in
// dropdown_widgets.js.
import { Dropdowns } from 'lunebar:/lunebar/helpers/dropdowns.js';
import { auto_align, height_cap } from 'lunebar:/lunebar/widgets/runtime/dropdown.js';
import { dropdown, w } from 'lunebar';
import { assert_eq, run, test, thrown } from '../harness.js';

/**
 * An anchor as the registry sees it, recording what it's told, registered with `set`.
 *
 * @param {Dropdowns} set
 * @param {string | null} name
 * @param {string} [output]
 * @param {string} [bar]
 */
function anchor(set, name, output = 'DP-1', bar = 'main') {
    const a = {
        name,
        output,
        bar,
        is_open: false,
        open() {
            a.is_open = true;
            set.opened(a);
        },
        close() {
            a.is_open = false;
            set.closed(a);
        },
    };
    set.add(a);
    return a;
}

test('one open at a time: opening one closes the other', () => {
    const set = new Dropdowns();
    const clock = anchor(set, 'clock');
    const volume = anchor(set, 'volume', 'HDMI-A-1');
    set.open('clock');
    assert_eq(set.current.get(), 'clock');
    set.open('volume', { output: 'HDMI-A-1' });
    assert_eq([clock.is_open, volume.is_open], [false, true]);
    assert_eq(set.current.get(), 'volume');
    volume.close();
    assert_eq(set.current.get(), null);
});

test('toggle and close by name; close() closes whichever is open', () => {
    const set = new Dropdowns();
    const clock = anchor(set, 'clock');
    const volume = anchor(set, 'volume');
    set.toggle('clock');
    assert_eq(clock.is_open, true);
    set.close('volume');
    assert_eq(clock.is_open, true, "closing one that isn't open does nothing");
    set.toggle('clock');
    assert_eq(clock.is_open, false);
    set.open('volume');
    set.close();
    assert_eq([volume.is_open, set.current.get()], [false, null]);
});

test('the output picks among copies, defaulting to the first bar', () => {
    const set = new Dropdowns();
    const first = anchor(set, 'clock', 'DP-1');
    const second = anchor(set, 'clock', 'HDMI-A-1');
    set.open('clock');
    assert_eq([first.is_open, second.is_open], [true, false]);
    set.open('clock', { output: 'HDMI-A-1' });
    assert_eq([first.is_open, second.is_open], [false, true]);
    assert_eq(
        thrown(() => set.open('clock', { output: 'eDP-1' })).message,
        "no dropdown named 'clock' on output 'eDP-1'; it's on DP-1, HDMI-A-1",
    );
});

test('with no output given, the focused output’s copy opens', () => {
    /** @type {string | null} */
    let focused = 'HDMI-A-1';
    const set = new Dropdowns(() => focused);
    const first = anchor(set, 'clock', 'DP-1');
    const second = anchor(set, 'clock', 'HDMI-A-1');
    set.open('clock');
    assert_eq([first.is_open, second.is_open], [false, true]);
    focused = 'eDP-1';
    set.open('clock');
    assert_eq(first.is_open, true, 'no copy on the focused output: the first bar’s');
});

test('hiding a bar closes its dropdown; one on a hidden bar won’t open', () => {
    const set = new Dropdowns();
    const main = anchor(set, 'clock', 'DP-1');
    const other = anchor(set, 'clock', 'HDMI-A-1');
    const side = anchor(set, 'volume', 'DP-1', 'side');
    set.open('volume');
    set.hide_bars(['main@DP-1']);
    assert_eq(side.is_open, true, 'another bar on the output');
    set.open('clock', { output: 'HDMI-A-1' });
    set.hide_bars(['main@DP-1', 'main@HDMI-A-1']);
    assert_eq(other.is_open, false);
    assert_eq(
        thrown(() => set.toggle('clock', { output: 'DP-1' })).message,
        "dropdown 'clock' is on bar 'main', hidden on DP-1",
    );
    set.close('clock', { output: 'DP-1' });
    set.hide_bars(['main@DP-1']);
    set.open('clock');
    assert_eq([main.is_open, other.is_open], [false, true], 'no output given: a shown copy');
    const top = anchor(set, 'clock', 'DP-1', 'top');
    set.open('clock', { output: 'DP-1' });
    assert_eq([main.is_open, top.is_open], [false, true], 'on the output: a shown bar’s copy');
});

test('an unknown name lists the known ones', () => {
    const set = new Dropdowns();
    anchor(set, 'clock');
    anchor(set, 'volume');
    anchor(set, null);
    assert_eq(
        thrown(() => set.toggle('clok')).message,
        "no dropdown named 'clok' (did you mean 'clock'?); dropdowns: clock, volume",
    );
    assert_eq(
        thrown(() => new Dropdowns().open('x')).message,
        "no dropdown named 'x'; dropdowns: none",
    );
});

test('a removed anchor no longer opens by name', () => {
    const set = new Dropdowns();
    const a = { name: 'clock', output: 'DP-1', bar: 'main', open() {}, close() {} };
    const remove = set.add(a);
    remove();
    assert_eq(
        thrown(() => set.open('clock')).message.startsWith("no dropdown named 'clock'"),
        true,
    );
});

test('bar.dropdown: current is read-only', () => {
    assert_eq(dropdown.current.get(), null);
    assert_eq('set' in dropdown.current, false);
    assert_eq(
        thrown(() => dropdown.open('nothing')).message,
        "no dropdown named 'nothing'; dropdowns: none",
    );
});

test('w.dropdown: options with defaults, checked at the call', () => {
    const content = () => 'x';
    const spec = w.dropdown(content, { align: 'end', max_height: 300 });
    assert_eq(spec.content === content, true);
    assert_eq(spec.options, {
        align: 'end',
        arrow: false,
        class: null,
        max_height: 300,
        button: 'left',
    });
    assert_eq(
        thrown(() => w.dropdown(content, /** @type {any} */ ({ alin: 'end' }))).message,
        "w.dropdown: 'alin' is not an option (did you mean 'align'?)",
    );
    assert_eq(
        thrown(() => w.dropdown(content, /** @type {any} */ ({ button: 'back' }))).message,
        `w.dropdown: 'button': expected one of 'left', 'middle', 'right', 'none', got the string "back"`,
    );
    assert_eq(
        thrown(() => w.dropdown(content, { max_height: 0 })).message,
        "w.dropdown: 'max_height': expected a number of pixels above 0, or null, got 0",
    );
    assert_eq(w.dropdown(content, { max_height: null }).options.max_height, null);
});

test('the dropdown prop takes a widget, a function, w.dropdown or false', () => {
    w.button('x', { dropdown: () => 'y' });
    w.button('x', { dropdown: w.label('y') });
    w.label('x', { dropdown: w.dropdown(() => 'y') });
    w.label('x', { dropdown: w.dropdown(w.label('y')) });
    w.label('x', { dropdown: false });
    assert_eq(
        thrown(() => w.dropdown(/** @type {any} */ ('calendar'))).message,
        'w.dropdown: expected a widget or a function that builds the content, got a string',
    );
    assert_eq(
        thrown(() => w.label('x', { dropdown: /** @type {any} */ ('calendar') })).message,
        'w.label: \'dropdown\': expected a widget or a function that builds the content, w.dropdown(...) or false, got the string "calendar"',
    );
});

test('auto alignment by thirds of the bar', () => {
    assert_eq(auto_align(100, 1920), 'start');
    assert_eq(auto_align(960, 1920), 'center');
    assert_eq(auto_align(1800, 1920), 'end');
});

test('height cap: the output less the bar and some room, or max_height when smaller', () => {
    const geometry = { monitor_height: 1080, window_height: 32 };
    assert_eq(height_cap(geometry, null), 1032);
    assert_eq(height_cap(geometry, 400), 400);
    assert_eq(height_cap(geometry, 2000), 1032);
    assert_eq(height_cap(null, null), null, 'not in a shown window');
    assert_eq(height_cap(null, 400), 400);
    assert_eq(
        height_cap({ monitor_height: null, window_height: 32 }, null),
        null,
        'no monitor yet',
    );
});

test('bar.dropdown refuses a name that is not a string', () => {
    const calls = /** @type {const} */ (['open', 'close', 'toggle']);
    for (const call of calls) {
        const message = thrown(() => dropdown[call](/** @type {*} */ (42))).message;
        assert_eq(message.startsWith(`bar.dropdown.${call}: expected a string`), true, message);
    }
    dropdown.close();
});

await run();
