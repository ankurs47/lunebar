// The config's `bars` as plain specs (config.md, "Bars"): each bar's window options, which outputs
// it goes on, and its sections, built for every output it lands on. The host owns the windows;
// `BarProvider` answers it: which bars go on the outputs connected now, and their content.
import { a, ConfigError, is_plain_object } from './config.js';
import { callback, host } from './host.js';
import { output_match } from './outputs.js';
import { Owner, root } from './owner.js';
import { report } from './report.js';
import { module_host } from './widgets/group.js';
import { fill, Mount } from './widgets/mount.js';
import { Range } from './widgets/range.js';
import { Widget } from './widgets/widget.js';

const POSITIONS = ['top', 'bottom'];
const LAYERS = ['background', 'bottom', 'top', 'overlay'];
const SIDES = /** @type {const} */ (['top', 'right', 'bottom', 'left']);
const SECTIONS = /** @type {const} */ (['left', 'center', 'right']);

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
        (side) => errors.check(() => children(options[side], `${path}.${side}`)) ?? [],
    );
    const zero = { top: 0, right: 0, bottom: 0, left: 0 };
    const spec = {
        name,
        sections,
        output: errors.check(() => output_match(options.output, `${path}.output`)) ?? (() => false),
        position:
            errors.check(() => one_of(POSITIONS, options.position ?? 'top', `${path}.position`)) ??
            'top',
        layer: errors.check(() => one_of(LAYERS, options.layer ?? 'top', `${path}.layer`)) ?? 'top',
        height: errors.check(() => pixels(options.height ?? 0, `${path}.height`)) ?? 0,
        exclusive:
            errors.check(() => boolean(options.exclusive ?? true, `${path}.exclusive`)) ?? true,
        namespace:
            errors.check(() => string(options.namespace ?? 'lunebar', `${path}.namespace`)) ??
            'lunebar',
        classes: [
            ...new Set([
                'bar',
                name,
                ...(errors.check(() => classes(options.class, `${path}.class`)) ?? []),
            ]),
        ],
        margin: errors.check(() => margins(options.margin ?? 0, `${path}.margin`)) ?? zero,
    };
    errors.throw_any();
    return /** @type {BarSpec} */ (spec);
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
 * A bar's widgets for one output: a centre box of `box.left`, `.center` and `.right`, under an
 * owner the caller disposes when the content goes.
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
        return new Widget('center_box', {
            start_widget: start,
            center_widget: center,
            end_widget: end,
        });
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
    const box = new Widget('box');
    box.add_class(side);
    fill(new Range(module_host(box)), children, mount);
    return box;
}

/**
 * Answers the host for one runtime's bars: on `outputs` it says which bars go where
 * (`host.set_bars`), on `build` it builds a placement's content and hands it over
 * (`host.set_content`), on `unbuild` it disposes that content's owner.
 */
export class BarProvider {
    /** @type {Map<string, Owner>} content owners by placement key */
    #built = new Map();

    /** @param {BarSpec[]} specs */
    constructor(specs) {
        this.specs = specs;
        this.callback = callback((kind, payload) => root.run(() => this.#event(kind, payload)));
    }

    /** Hands the bars to the host, which asks for placements from now on. */
    start() {
        host.place_bars(this.callback);
    }

    /**
     * @param {string} kind
     * @param {any} payload
     */
    #event(kind, payload) {
        try {
            if (kind === 'outputs') host.set_bars(this.placements(payload));
            else if (kind === 'build') this.#build(payload.key, payload.bar, payload.output);
            else if (kind === 'unbuild') this.#unbuild(payload.key);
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
                .map(
                    ({ name, position, layer, height, exclusive, namespace, classes, margin }) => ({
                        key: `${name}@${output.connector}`,
                        output: output.connector,
                        window: {
                            name,
                            position,
                            layer,
                            height,
                            exclusive,
                            namespace,
                            classes,
                            margin,
                        },
                    }),
                ),
        );
    }

    /**
     * @param {string} key the placement
     * @param {string} bar the bar's name
     * @param {import('./outputs.js').Output} output
     */
    #build(key, bar, output) {
        const spec = this.specs.find((s) => s.name === bar);
        if (!spec) return;
        this.#unbuild(key);
        const { widget, owner } = build_content(spec, output);
        this.#built.set(key, owner);
        host.set_content(key, widget.id);
    }

    /** @param {string} key */
    #unbuild(key) {
        this.#built.get(key)?.dispose();
        this.#built.delete(key);
    }
}

/**
 * @param {unknown} value
 * @param {string} path
 * @returns {unknown[]}
 */
function children(value, path) {
    if (value === undefined) return [];
    if (!Array.isArray(value)) throw new ConfigError(`${path}: expected a list, got ${a(value)}`);
    return value;
}

/**
 * @param {string[]} choices
 * @param {unknown} value
 * @param {string} path
 * @returns {any}
 */
function one_of(choices, value, path) {
    if (typeof value === 'string' && choices.includes(value)) return value;
    throw new ConfigError(
        `${path}: expected ${choices.map((c) => `'${c}'`).join(', ')}, got ${show(value)}`,
    );
}

/**
 * @param {unknown} margin a number, or `{ top, right, bottom, left }`
 * @param {string} path
 */
function margins(margin, path) {
    if (typeof margin === 'number') {
        const px = pixels(margin, path);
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
        pixels(margin[s] ?? 0, `${path}.${s}`);
    return { top: side('top'), right: side('right'), bottom: side('bottom'), left: side('left') };
}

/**
 * @param {unknown} value
 * @param {string} path
 * @returns {string[]}
 */
function classes(value, path) {
    if (value === undefined) return [];
    const list = typeof value === 'string' ? value.split(/\s+/).filter(Boolean) : value;
    if (Array.isArray(list) && list.every((c) => typeof c === 'string')) return list;
    throw new ConfigError(`${path}: expected a string or a list of strings, got ${a(value)}`);
}

/**
 * @param {unknown} value
 * @param {string} path
 * @returns {number}
 */
function pixels(value, path) {
    if (Number.isInteger(value) && /** @type {number} */ (value) >= 0)
        return /** @type {number} */ (value);
    throw new ConfigError(`${path}: expected a whole number of pixels, got ${show(value)}`);
}

/**
 * @param {unknown} value
 * @param {string} path
 * @returns {boolean}
 */
function boolean(value, path) {
    if (typeof value === 'boolean') return value;
    throw new ConfigError(`${path}: expected true or false, got ${show(value)}`);
}

/**
 * @param {unknown} value
 * @param {string} path
 * @returns {string}
 */
function string(value, path) {
    if (typeof value === 'string' && value !== '') return value;
    throw new ConfigError(`${path}: expected a name, got ${show(value)}`);
}

/**
 * A value as messages show it: strings quoted, numbers as they are, others by kind.
 *
 * @param {unknown} value
 */
function show(value) {
    if (typeof value === 'string') return `'${value}'`;
    if (typeof value === 'number' || typeof value === 'boolean') return String(value);
    return a(value);
}
