// The config's bars as BarSpecs (#122, config.md "Bars"): options, output matching and errors.
// Building their content needs a display: tests/js/bar_content.js.
import LayerShell from 'gi://Gtk4LayerShell';
import Lunebar from 'gi://Lunebar';
import { bar_specs } from 'resource:///dev/lunebar/js/lunebar/bars.js';
import { ConfigError } from 'resource:///dev/lunebar/js/lunebar/config.js';
import { assert_eq, run, test } from './harness.js';
import 'lunebar';

const laptop = new Lunebar.Output({
    connector: 'eDP-1',
    make: 'BOE',
    model: 'NE135',
    description: 'BOE NE135 (eDP-1)',
});
const desk = new Lunebar.Output({
    connector: 'DP-2',
    make: 'Dell Inc.',
    model: 'U2723QE',
    description: 'Dell U2723QE (DP-2)',
});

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
    return [laptop, desk].filter((o) => spec.output.matches(o)).map((o) => o.connector);
}

test('defaults: a top bar on every output, sized by its content', () => {
    const [spec] = bar_specs({ main: {} });
    assert_eq(spec.name, 'main');
    assert_eq(spec.position, Lunebar.BarPosition.TOP);
    assert_eq(spec.layer, LayerShell.Layer.TOP);
    assert_eq(spec.height, 0);
    assert_eq(spec.exclusive, true);
    assert_eq(spec.namespace, 'lunebar');
    assert_eq(spec.margin_top + spec.margin_right + spec.margin_bottom + spec.margin_left, 0);
    assert_eq(JSON.stringify(spec.css_classes()), '["bar","main"]');
    assert_eq(JSON.stringify(matched(undefined)), '["eDP-1","DP-2"]');
});

test('options become properties, one spec per bar in order', () => {
    const specs = bar_specs({
        top: { position: 'bottom', layer: 'overlay', height: 30, exclusive: false, namespace: 'x' },
        side: { margin: { top: 4, left: 8 }, class: 'a b' },
        all: { margin: 2, class: ['c'] },
    });
    assert_eq(specs.map((s) => s.name).join(), 'top,side,all');
    const [top, side, all] = specs;
    assert_eq(top.position, Lunebar.BarPosition.BOTTOM);
    assert_eq(top.layer, LayerShell.Layer.OVERLAY);
    assert_eq(top.height, 30);
    assert_eq(top.exclusive, false);
    assert_eq(top.namespace, 'x');
    assert_eq(
        [side.margin_top, side.margin_right, side.margin_bottom, side.margin_left].join(),
        '4,0,0,8',
    );
    assert_eq(JSON.stringify(side.css_classes()), '["bar","side","a","b"]');
    assert_eq(
        [all.margin_top, all.margin_right, all.margin_bottom, all.margin_left].join(),
        '2,2,2,2',
    );
    assert_eq(JSON.stringify(all.css_classes()), '["bar","all","c"]');
});

test('output: globs, fields, RegExps, functions and lists', () => {
    assert_eq(JSON.stringify(matched('DP-*')), '["DP-2"]');
    assert_eq(JSON.stringify(matched({ make: 'BOE' })), '["eDP-1"]');
    assert_eq(JSON.stringify(matched({ model: /^u27/i })), '["DP-2"]');
    assert_eq(JSON.stringify(matched({ make: 'BOE', model: 'other' })), '[]', 'every field');
    assert_eq(JSON.stringify(matched((o) => o.connector.startsWith('e'))), '["eDP-1"]');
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
            "bars.main.position: expected 'top', 'bottom', got 'left'",
            'bars.main.height: expected a whole number of pixels, got -1',
            "bars.main.exclusive: expected true or false, got 'yes'",
            'bars.other.left: expected a list, got a string',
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
        "bars.m.exclusive: expected true or false, got 'yes'",
    );
    assert_eq(
        errors({ m: { output: { modle: 'x' } } })[0],
        "bars.m.output.modle: not a match field (did you mean 'model'?)",
    );
    assert_eq(
        errors({ m: { output: [1] } })[0].startsWith('bars.m.output[0]: expected a connector glob'),
        true,
    );
    // Valid in JS, not in PCRE2, which GLib's regexes use.
    assert_eq(
        errors({ m: { output: { model: /[\d-z]/ } } })[0].startsWith('bars.m.output.model: '),
        true,
    );
    assert_eq(errors({ m: { margin: { up: 1 } } })[0], 'bars.m.margin.up: not a side');
    assert_eq(
        errors({ m: { class: [1] } })[0],
        'bars.m.class: expected a string or a list of strings, got an array',
    );
    assert_eq(
        errors({ m: { layer: 'middle' } })[0],
        "bars.m.layer: expected 'background', 'bottom', 'top', 'overlay', got 'middle'",
    );
});

await run();
