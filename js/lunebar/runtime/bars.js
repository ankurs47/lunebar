// The config's `bars` as plain specs (config.md, "Bars"): each bar's window options, which outputs
// it goes on, and its sections, built for every output it lands on. The host owns the windows;
// `BarProvider` answers it: which bars go on the outputs connected now, and their content.

import '../widgets/primitives/icon.js';
import '../widgets/primitives/label.js';
import { host, subscribe } from '../core/host.js';
import { report } from '../core/report.js';
import { dropdowns } from '../helpers/dropdowns.js';
import { Owner, root } from '../reactive/owner.js';
import { boolean, expect, one_of } from '../validate/checks.js';
import { module_host } from '../widgets/primitives/group.js';
import { fill, Mount } from '../widgets/runtime/mount.js';
import { Range } from '../widgets/runtime/range.js';
import { Widget } from '../widgets/runtime/widget.js';
import { a, ConfigError, is_plain_object } from './config.js';
import { output_match } from './outputs.js';

const POSITION = one_of('top', 'bottom');
const LAYER = one_of('background', 'bottom', 'top', 'overlay');
const SIDES = /** @type {const} */ (['top', 'right', 'bottom', 'left']);
const SECTIONS = /** @type {const} */ (['left', 'center', 'right']);

/** @typedef {import('../validate/checks.js').Check} Check */

/**
 * A bar's layer-shell window, as the host makes it.
 *
 * @typedef {object} WindowOptions
 * @property {'top' | 'bottom'} position
 * @property {'background' | 'bottom' | 'top' | 'overlay'} layer
 * @property {number} height 0 lets the content's natural height (CSS) decide
 * @property {boolean} exclusive
 * @property {string} namespace
 * @property {string[]} classes the window's: `bar`, the bar's name, then its own
 * @property {{ top: number, right: number, bottom: number, left: number }} margin
 * @property {boolean} hide_on_fullscreen unmapped while its output shows a fullscreen window
 */

/**
 * @typedef {WindowOptions & {
 *   name: string,
 *   output: import('./outputs.js').OutputMatch,
 *   sections: unknown[][],
 * }} BarSpec
 */

/**
 * One spec per bar, in the config's order. Throws a ConfigError listing every bad value.
 *
 * @param {Record<string, import('./config.js').BarConfig>} bars validated by `validate`
 * @returns {BarSpec[]}
 */
export function bar_specs(bars) {
    const errors = new Errors();
    const specs = Object.entries(bars).map(([name, options]) =>
        errors.check(() => bar_spec(name, options)),
    );
    errors.throw_any();
    return /** @type {BarSpec[]} */ (specs);
}

/**
 * @param {string} name
 * @param {import('./config.js').BarConfig} options
 * @returns {BarSpec}
 */
function bar_spec(name, options) {
    const path = `bars.${name}`;
    const errors = new Errors();
    const sections = SECTIONS.map(
        (side) => errors.check(() => expect(list, options[side] ?? [], `${path}.${side}`)) ?? [],
    );
    const zero = { top: 0, right: 0, bottom: 0, left: 0 };
    /**
     * @param {import('../validate/checks.js').Check} check
     * @param {keyof import('./config.js').BarConfig} key
     * @param {unknown} fallback the default, and the value while it's wrong
     */
    const option = (check, key, fallback) =>
        errors.check(() => expect(check, options[key] ?? fallback, `${path}.${key}`)) ?? fallback;
    const spec = {
        name,
        sections,
        output: errors.check(() => output_match(options.output, `${path}.output`)) ?? (() => false),
        position: option(POSITION, 'position', 'top'),
        layer: option(LAYER, 'layer', 'top'),
        height: option(pixels, 'height', 0),
        exclusive: option(boolean, 'exclusive', true),
        namespace: option(namespace, 'namespace', 'lunebar'),
        classes: bar_classes(name, options, errors),
        margin: errors.check(() => margins(options.margin ?? 0, `${path}.margin`)) ?? zero,
        hide_on_fullscreen: option(boolean, 'hide_on_fullscreen', false),
    };
    errors.throw_any();
    return /** @type {BarSpec} */ (spec);
}

/**
 * A bar's CSS classes: `bar`, its name, `position-<edge>` (so base.css turns edge-aware variables
 * (theming.md) the right way; not a bare `top`, which a bar's name may already be) and its own.
 *
 * @param {string} name
 * @param {import('./config.js').BarConfig} options
 * @param {Errors} errors
 */
function bar_classes(name, options, errors) {
    const own = errors.check(() => class_names(options.class, `bars.${name}.class`)) ?? [];
    const edge = options.position === 'bottom' ? 'position-bottom' : 'position-top';
    return [...new Set(['bar', name, edge, ...own])];
}

/** ConfigErrors collected, so one pass reports every bad value. */
class Errors {
    /** @type {string[]} */
    messages = [];

    /**
     * `fn()`, or undefined after recording the ConfigError it threw.
     *
     * @template T
     * @param {() => T} fn
     * @returns {T | undefined}
     */
    check(fn) {
        try {
            return fn();
        } catch (e) {
            if (!(e instanceof ConfigError)) throw e;
            this.messages.push(e.message);
            return undefined;
        }
    }

    throw_any() {
        if (this.messages.length > 0) throw new ConfigError(this.messages.join('\n'));
    }
}

/**
 * A bar's widgets for one output: a centre box, `.bar_root`, of `box.left`, `.center` and
 * `.right`, under an owner the caller disposes when the content goes.
 *
 * @param {BarSpec} spec
 * @param {import('./outputs.js').Output} output
 * @returns {{ widget: Widget, owner: Owner }}
 */
export function build_content(spec, output) {
    const owner = new Owner(null);
    const mount = new Mount({ output, bar: spec.name, position: spec.position, owner });
    const widget = owner.run(() => {
        const [start, center, end] = SECTIONS.map((side, i) =>
            section(side, spec.sections[i], mount),
        );
        const root = mount.widget('center_box', {
            start_widget: start,
            center_widget: center,
            end_widget: end,
        });
        root.add_class('bar_root');
        return root;
    });
    return { widget, owner };
}

/**
 * A `box.left` (or `.center`, `.right`) whose children get `.module`, groups' children in their
 * place (theming.md).
 *
 * @param {string} side
 * @param {unknown[]} children
 * @param {Mount} mount
 */
function section(side, children, mount) {
    const box = mount.widget('box');
    box.add_class(side);
    fill(new Range(module_host(box)), children, mount);
    return box;
}

/**
 * Answers the host for one runtime's bars: on `outputs` it says which bars go where
 * (`host.set_bars`), on `build` it builds a placement's content and hands it over
 * (`host.set_content`), on `unbuild` it disposes that content's owner, and on `hidden` it tells the
 * dropdowns which bars are hidden.
 */
export class BarProvider {
    /** @type {Map<string, Owner>} content owners by placement key */
    #built = new Map();

    /** @param {BarSpec[]} specs */
    constructor(specs) {
        this.specs = specs;
    }

    /** Hands the bars to the host, which asks for placements from now on. */
    start() {
        subscribe(root, 'place_bars', [], (...event) => root.run(() => this.#event(event)));
    }

    /** @param {import('../generated/host_functions.js').BarsEvent} event */
    #event([kind, payload]) {
        try {
            if (kind === 'outputs') host.set_bars(this.placements(payload));
            else if (kind === 'build') this.#build(payload.key, payload.bar, payload.output);
            else if (kind === 'unbuild') this.#unbuild(payload.key);
            else if (kind === 'hidden') dropdowns.hide_bars(payload);
        } catch (e) {
            report(e, `the bars (${kind})`);
        }
    }

    /**
     * The bars for `outputs`: one per output and matching spec, keyed `name@connector`.
     *
     * @param {import('./outputs.js').Output[]} outputs
     */
    placements(outputs) {
        return outputs.flatMap((output) =>
            this.specs
                .filter((spec) => spec.output(output))
                .map((spec) => ({
                    key: `${spec.name}@${output.connector}`,
                    output: output.connector,
                    window: {
                        name: spec.name,
                        position: spec.position,
                        layer: spec.layer,
                        height: spec.height,
                        exclusive: spec.exclusive,
                        namespace: spec.namespace,
                        classes: spec.classes,
                        margin: spec.margin,
                        hide_on_fullscreen: spec.hide_on_fullscreen,
                    },
                })),
        );
    }

    /**
     * @param {string} key the placement
     * @param {string} bar the bar's name
     * @param {import('../generated/host_functions.js').Output | { connector: string }} output
     */
    #build(key, bar, output) {
        const spec = this.specs.find((s) => s.name === bar);
        if (!spec) return;
        this.#unbuild(key);
        const full = { make: '', model: '', description: '', ...output };
        const { widget, owner } = build_content(spec, full);
        this.#built.set(key, owner);
        host.set_content(key, widget.id);
    }

    /** @param {string} key */
    #unbuild(key) {
        this.#built.get(key)?.dispose();
        this.#built.delete(key);
    }
}

/** @type {Check} */
const list = (v) => (Array.isArray(v) ? null : 'a list');

/** @type {Check} */
const pixels = (v) =>
    typeof v === 'number' && Number.isInteger(v) && v >= 0 ? null : 'a whole number of pixels';

/** @type {Check} */
const namespace = (v) => (typeof v === 'string' && v !== '' ? null : 'a name');

/** @type {Check} */
const strings = (v) =>
    typeof v === 'string' || (Array.isArray(v) && v.every((c) => typeof c === 'string'))
        ? null
        : 'a string or a list of strings';

/**
 * @param {unknown} margin a number, or `{ top, right, bottom, left }`
 * @param {string} path
 */
function margins(margin, path) {
    if (typeof margin === 'number') {
        const px = expect(pixels, margin, path);
        return { top: px, right: px, bottom: px, left: px };
    }
    if (!is_plain_object(margin)) {
        throw new ConfigError(
            `${path}: expected a number or { top, right, bottom, left }, got ${a(margin)}`,
        );
    }
    for (const key of Object.keys(margin)) {
        if (!SIDES.includes(/** @type {any} */ (key)))
            throw new ConfigError(`${path}.${key}: not a side`);
    }
    const side = (/** @type {(typeof SIDES)[number]} */ s) =>
        /** @type {number} */ (expect(pixels, margin[s] ?? 0, `${path}.${s}`));
    return { top: side('top'), right: side('right'), bottom: side('bottom'), left: side('left') };
}

/**
 * @param {unknown} value
 * @param {string} path
 * @returns {string[]}
 */
function class_names(value, path) {
    if (value === undefined) return [];
    const checked = /** @type {string | string[]} checked by `strings` */ (
        expect(strings, value, path)
    );
    return typeof checked === 'string' ? checked.split(/\s+/).filter(Boolean) : checked;
}
