// The config's `bars` as the specs Vala places on outputs (config.md, "Bars"): each bar's options
// as BarSpec properties, and its sections built for every output it lands on.
import Gtk from 'gi://Gtk?version=4.0';
import LayerShell from 'gi://Gtk4LayerShell';
import Lunebar from 'gi://Lunebar';
import { a, ConfigError, is_plain_object } from './config.js';
import { output_match } from './outputs.js';
import { Owner } from './owner.js';
import { box_host, fill, Mount } from './widgets/mount.js';
import { Range } from './widgets/range.js';

const POSITIONS = { top: Lunebar.BarPosition.TOP, bottom: Lunebar.BarPosition.BOTTOM };
const LAYERS = {
    background: LayerShell.Layer.BACKGROUND,
    bottom: LayerShell.Layer.BOTTOM,
    top: LayerShell.Layer.TOP,
    overlay: LayerShell.Layer.OVERLAY,
};
const SIDES = /** @type {const} */ (['top', 'right', 'bottom', 'left']);
const SECTIONS = /** @type {const} */ (['left', 'center', 'right']);

/**
 * One spec per bar, in the config's order. Throws a ConfigError listing every bad value.
 *
 * @param {Record<string, import('./config.js').BarConfig>} bars validated by `validate`
 * @returns {Lunebar.BarSpec[]}
 */
export function bar_specs(bars) {
    const errors = new Errors();
    const specs = Object.entries(bars).map(([name, options]) =>
        errors.check(() => bar_spec(name, options)),
    );
    errors.throw_any();
    return /** @type {Lunebar.BarSpec[]} */ (specs);
}

/**
 * @param {string} name
 * @param {import('./config.js').BarConfig} options
 */
function bar_spec(name, options) {
    const path = `bars.${name}`;
    const errors = new Errors();
    const sections = SECTIONS.map(
        (side) => errors.check(() => children(options[side], `${path}.${side}`)) ?? [],
    );
    const spec = Lunebar.BarSpec.new(name, (output) => build_content(name, sections, output));
    /** @param {string} key @param {() => unknown} value */
    const set = (key, value) => {
        const v = errors.check(value);
        if (v !== undefined) spec[key] = v;
    };
    set('output', () => output_match(options.output, `${path}.output`));
    set('position', () => pick(POSITIONS, options.position ?? 'top', `${path}.position`));
    set('layer', () => pick(LAYERS, options.layer ?? 'top', `${path}.layer`));
    set('height', () => pixels(options.height ?? 0, `${path}.height`));
    set('exclusive', () => boolean(options.exclusive ?? true, `${path}.exclusive`));
    set('namespace', () => string(options.namespace ?? 'lunebar', `${path}.namespace`));
    set('classes', () => classes(options.class, `${path}.class`));
    errors.check(() => set_margin(spec, options.margin ?? 0, `${path}.margin`));
    errors.throw_any();
    return spec;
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
 * The bar's widgets for one output, under an owner disposed when the bar goes.
 *
 * @param {string} name
 * @param {unknown[][]} sections the children of `left`, `center` and `right`
 * @param {Lunebar.Output} output
 */
function build_content(name, sections, output) {
    const owner = new Owner(null);
    const mount = new Mount({ output, bar: name, owner });
    const [left, center, right] = SECTIONS.map((side, i) => section(side, sections[i], mount));
    const box = new Gtk.CenterBox({ start_widget: left, center_widget: center, end_widget: right });
    dispose_when_removed(box, owner);
    return box;
}

/**
 * Disposes `owner` when `widget`, once placed, leaves its parent: the bar window going unparents
 * it at once, while its `destroy` waits until JS lets go of it.
 *
 * @param {Gtk.Widget} widget
 * @param {Owner} owner
 */
function dispose_when_removed(widget, owner) {
    let placed = false;
    const id = widget.connect('notify::parent', () => {
        if (widget.get_parent()) {
            placed = true;
        } else if (placed) {
            widget.disconnect(id);
            owner.dispose();
        }
    });
}

/**
 * A `box.left` (or `.center`, `.right`) whose children get `.module` (theming.md).
 *
 * @param {string} side
 * @param {unknown[]} children
 * @param {Mount} mount
 */
function section(side, children, mount) {
    const box = new Gtk.Box({ css_classes: [side] });
    const host = box_host(box);
    fill(
        new Range({
            place: (widget, after) => {
                widget.add_css_class('module');
                host.place(widget, after);
            },
            remove: host.remove,
        }),
        children,
        mount,
    );
    return box;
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
 * @template T
 * @param {Record<string, T>} choices
 * @param {unknown} value
 * @param {string} path
 * @returns {T}
 */
function pick(choices, value, path) {
    if (typeof value === 'string' && Object.hasOwn(choices, value)) return choices[value];
    const names = Object.keys(choices).map((c) => `'${c}'`);
    throw new ConfigError(`${path}: expected ${names.join(', ')}, got ${show(value)}`);
}

/**
 * @param {Lunebar.BarSpec} spec
 * @param {unknown} margin a number, or `{ top, right, bottom, left }`
 * @param {string} path
 */
function set_margin(spec, margin, path) {
    if (typeof margin === 'number') {
        for (const side of SIDES) spec[`margin_${side}`] = pixels(margin, path);
        return;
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
    for (const side of SIDES) spec[`margin_${side}`] = pixels(margin[side] ?? 0, `${path}.${side}`);
}

/**
 * @param {unknown} value
 * @param {string} path
 */
function classes(value, path) {
    if (value === undefined) return [];
    const list = typeof value === 'string' ? value.split(/\s+/).filter(Boolean) : value;
    if (Array.isArray(list) && list.every((c) => typeof c === 'string')) return list;
    throw new ConfigError(`${path}: expected a string or a list of strings, got ${a(value)}`);
}

/** @param {unknown} value @param {string} path */
function pixels(value, path) {
    if (Number.isInteger(value) && /** @type {number} */ (value) >= 0)
        return /** @type {number} */ (value);
    throw new ConfigError(`${path}: expected a whole number of pixels, got ${show(value)}`);
}

/** @param {unknown} value @param {string} path */
function boolean(value, path) {
    if (typeof value === 'boolean') return value;
    throw new ConfigError(`${path}: expected true or false, got ${show(value)}`);
}

/** @param {unknown} value @param {string} path */
function string(value, path) {
    if (typeof value === 'string' && value !== '') return value;
    throw new ConfigError(`${path}: expected a name, got ${show(value)}`);
}

/** A value as messages show it: strings quoted, numbers as they are, others by kind. */
function show(value) {
    if (typeof value === 'string') return `'${value}'`;
    if (typeof value === 'number' || typeof value === 'boolean') return String(value);
    return a(value);
}
