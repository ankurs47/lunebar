// The config's bars as plain specs (#122, config.md "Bars"): options, output matching and errors.
// Building their content needs a display: tests/js/bar_content.js.
import { BarProvider, bar_specs } from 'lunebar:/lunebar/runtime/bars.js';
import { ConfigError } from 'lunebar:/lunebar/runtime/config.js';
import { assert_eq, run, test, thrown } from '../harness.js';
import 'lunebar';

const laptop = {
    connector: 'eDP-1',
    make: 'BOE',
    model: 'NE135',
    description: 'BOE NE135 (eDP-1)',
};
const desk = {
    connector: 'DP-2',
    make: 'Dell Inc.',
    model: 'U2723QE',
    description: 'Dell U2723QE (DP-2)',
};

/** @param {Record<string, object>} bars */
function errors(bars) {
    try {
        bar_specs(bars);
    } catch (e) {
        if (e instanceof ConfigError) return e.message.split('\n');
        throw e;
    }
    throw new Error('expected a ConfigError');
}

/** @param {unknown} output */
function matched(output) {
    const [spec] = bar_specs({ main: { output } });
    return [laptop, desk].filter((o) => spec.output(o)).map((o) => o.connector);
}

test('defaults: a top bar on every output, sized by its content', () => {
    const [spec] = bar_specs({ main: {} });
    assert_eq(spec.name, 'main');
    assert_eq(spec.position, 'top');
    assert_eq(spec.layer, 'top');
    assert_eq(spec.height, 0);
    assert_eq(spec.exclusive, true);
    assert_eq(spec.namespace, 'lunebar');
    assert_eq(spec.margin, { top: 0, right: 0, bottom: 0, left: 0 });
    assert_eq(spec.classes, ['bar', 'main', 'position-top']);
    assert_eq(spec.hide_on_fullscreen, false);
    assert_eq(matched(undefined), ['eDP-1', 'DP-2']);
});

test('hide_on_fullscreen reaches the window and is checked', () => {
    const provider = new BarProvider(bar_specs({ main: { hide_on_fullscreen: true } }));
    assert_eq(provider.placements([laptop])[0].window.hide_on_fullscreen, true);
    assert_eq(
        // A wrong type on purpose: what a config without type checks may pass.
        thrown(() => bar_specs({ main: { hide_on_fullscreen: /** @type {any} */ ('yes') } }))
            .message,
        'bars.main.hide_on_fullscreen: expected true or false, got the string "yes"',
    );
});

test('options become window options, one spec per bar in order', () => {
    const specs = bar_specs({
        top: { position: 'bottom', layer: 'overlay', height: 30, exclusive: false, namespace: 'x' },
        side: { margin: { top: 4, left: 8 }, class: 'a b' },
        all: { margin: 2, class: ['c'] },
    });
    assert_eq(specs.map((s) => s.name).join(), 'top,side,all');
    const [top, side, all] = specs;
    assert_eq(
        [top.position, top.layer, top.height, top.exclusive, top.namespace],
        ['bottom', 'overlay', 30, false, 'x'],
    );
    assert_eq(side.margin, { top: 4, right: 0, bottom: 0, left: 8 });
    assert_eq(top.classes, ['bar', 'top', 'position-bottom']);
    assert_eq(side.classes, ['bar', 'side', 'position-top', 'a', 'b']);
    assert_eq(all.margin, { top: 2, right: 2, bottom: 2, left: 2 });
    assert_eq(all.classes, ['bar', 'all', 'position-top', 'c']);
});

test('placements: one per output and matching bar, keyed by name and connector', () => {
    const provider = new BarProvider(
        bar_specs({ main: {}, side: { output: 'DP-*', position: 'bottom' } }),
    );
    const placed = provider.placements([laptop, desk]);
    assert_eq(
        placed.map((p) => p.key),
        ['main@eDP-1', 'main@DP-2', 'side@DP-2'],
    );
    assert_eq(placed[2].output, 'DP-2');
    assert_eq(placed[2].window.position, 'bottom');
});

test('output: globs, fields, RegExps, functions and lists', () => {
    assert_eq(JSON.stringify(matched('DP-*')), '["DP-2"]');
    assert_eq(JSON.stringify(matched({ make: 'BOE' })), '["eDP-1"]');
    assert_eq(JSON.stringify(matched({ model: /^u27/i })), '["DP-2"]');
    assert_eq(JSON.stringify(matched({ make: 'BOE', model: 'other' })), '[]', 'every field');
    const laptop_only = (/** @type {{ connector: string }} */ o) => o.connector.startsWith('e');
    assert_eq(JSON.stringify(matched(laptop_only)), '["eDP-1"]');
    assert_eq(JSON.stringify(matched(['eDP-1', { connector: 'DP-2' }])), '["eDP-1","DP-2"]');
});

test('a function that throws matches nothing', () => {
    assert_eq(
        JSON.stringify(
            matched(() => {
                throw new Error('oops');
            }),
        ),
        '[]',
    );
});

test('bad values are errors naming their path, all at once', () => {
    assert_eq(
        errors({
            main: { position: 'left', height: -1, exclusive: 'yes' },
            other: { output: { modle: 'x' }, margin: { up: 1 }, left: 'clock' },
        }).join('\n'),
        [
            `bars.main.position: expected one of 'top', 'bottom', got the string "left"`,
            'bars.main.height: expected a whole number of pixels, got -1',
            'bars.main.exclusive: expected true or false, got the string "yes"',
            'bars.other.left: expected a list, got the string "clock"',
            "bars.other.output.modle: not a match field (did you mean 'model'?)",
            'bars.other.margin.up: not a side',
        ].join('\n'),
    );
    assert_eq(
        errors({ m: { height: -1 } })[0],
        'bars.m.height: expected a whole number of pixels, got -1',
    );
    assert_eq(
        errors({ m: { exclusive: 'yes' } })[0],
        'bars.m.exclusive: expected true or false, got the string "yes"',
    );
    assert_eq(
        errors({ m: { output: { modle: 'x' } } })[0],
        "bars.m.output.modle: not a match field (did you mean 'model'?)",
    );
    assert_eq(
        errors({ m: { output: [1] } })[0].startsWith('bars.m.output[0]: expected a connector glob'),
        true,
    );
    assert_eq(errors({ m: { margin: { up: 1 } } })[0], 'bars.m.margin.up: not a side');
    assert_eq(
        errors({ m: { class: [1] } })[0],
        'bars.m.class: expected a string or a list of strings, got an array',
    );
    assert_eq(
        errors({ m: { layer: 'middle' } })[0],
        `bars.m.layer: expected one of 'background', 'bottom', 'top', 'overlay', got the string "middle"`,
    );
});

await run();
