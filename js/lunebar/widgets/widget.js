// A GTK widget as JS holds it (architecture.md, "Components are gtk::Widgets"): a handle and the
// generic widget host functions. A widget belongs to the owner current when it was made, and
// freeing it with that owner takes it out of the bar.
import { host, subscribe } from '../host.js';
import { current_owner } from '../owner.js';

/** The primitives' GTK widgets, by the names the host knows. */
/**
 * @typedef {'box' | 'center_box' | 'label' | 'button' | 'image' | 'picture' | 'popover'
 *   | 'scroll' | 'grid' | 'flow' | 'overlay' | 'stack' | 'revealer' | 'separator' | 'level_bar'
 *   | 'spinner' | 'graph' | 'calendar' | 'scale' | 'switch'} WidgetType
 */

/**
 * Where a widget sits in its window, and the sizes around it; `x` is from the window's left edge,
 * and `monitor_height` is null until the window is known to be on a monitor.
 *
 * @typedef {{ x: number, width: number, window_width: number, window_height: number,
 *   monitor_height: number | null }} Geometry
 */

/** @typedef {(payload: any) => void} Listener */

/** A GtkScrolledWindow's props to take its child's size, and scroll only past a set limit. */
export const SCROLLS_PAST_LIMIT = Object.freeze({
    hscrollbar_policy: 'never',
    propagate_natural_width: true,
    propagate_natural_height: true,
});

/**
 * A size limit as GTK takes it: whole, or -1 for none when `n` is 0 or less.
 *
 * @param {number} n
 */
export function gtk_limit(n) {
    return n > 0 ? Math.round(n) : -1;
}

export class Widget {
    /** @type {Set<string>} the CSS classes JS added */
    #classes = new Set();

    /**
     * @param {WidgetType} type
     * @param {Record<string, unknown>} [props] GObject properties by name, enums by nick
     */
    constructor(type, props = {}) {
        this.type = type;
        /** @type {number} */
        this.id = host.widget(type);
        current_owner().on_cleanup(() => host.free(this.id));
        for (const [name, value] of Object.entries(props)) this.set(name, value);
    }

    /**
     * Sets a property: `set('halign', 'center')`, `set('child', other_widget)`.
     *
     * @param {string} name
     * @param {unknown} value a plain value, a Widget, or null
     */
    set(name, value) {
        host.set(this.id, name, value instanceof Widget ? value.id : value);
    }

    /**
     * @param {string} name
     * @returns {any}
     */
    get(name) {
        return host.get(this.id, name);
    }

    /** @param {...string} names */
    add_class(...names) {
        for (const n of names) this.#classes.add(n);
        host.classes(this.id, names, []);
    }

    /** @param {...string} names */
    remove_class(...names) {
        for (const n of names) this.#classes.delete(n);
        host.classes(this.id, [], names);
    }

    /**
     * Whether JS added the class (GTK's own, such as `horizontal`, aren't tracked).
     *
     * @param {string} name
     */
    has_class(name) {
        return this.#classes.has(name);
    }

    /**
     * Puts `child` in this box right after `after`, or first when null, whether or not it's a
     * child yet. A popover goes on any widget, `after` ignored.
     *
     * @param {Widget} child
     * @param {Widget | null} after
     */
    place(child, after) {
        host.place(this.id, child.id, after?.id ?? 0);
    }

    /**
     * Where it sits on its output, or null when it isn't in a shown window.
     *
     * @returns {Geometry | null}
     */
    geometry() {
        return host.geometry(this.id);
    }

    /** @param {Widget} child */
    remove(child) {
        host.remove(this.id, child.id);
    }

    /**
     * Calls one of the few GTK methods that aren't properties, by GTK's name:
     * `invoke('add_named', page, 'main')` on a stack.
     *
     * @param {string} method
     * @param {...unknown} args plain values or Widgets
     * @returns {any}
     */
    invoke(method, ...args) {
        return host.invoke(this.id, method, ...args.map((a) => (a instanceof Widget ? a.id : a)));
    }

    /**
     * Listens to `event` (`clicked`, `click`, `scroll`, `hover`, `hold`, `change`, `toggle`,
     * `select`, `notify::<prop>`) until the current owner goes; returns a function that stops
     * listening sooner.
     *
     * @param {string} event
     * @param {Listener} fn gets the event's payload
     */
    on(event, fn) {
        const handle = subscribe(current_owner(), 'connect', [this.id, event], (_, payload) =>
            fn(payload),
        );
        return () => handle.close();
    }

    /**
     * Emits `event` as a user would; for tests.
     *
     * @param {'clicked' | 'toggle' | 'change' | 'select'} event
     * @param {unknown} [value] the scale's new value, the calendar's date
     */
    emit(event, value = null) {
        host.emit(this.id, event, value);
    }
}
