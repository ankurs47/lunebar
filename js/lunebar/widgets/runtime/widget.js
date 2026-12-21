// A GTK widget as JS holds it (architecture.md, "Components are gtk::Widgets"): a handle and the
// generic widget host functions. A widget belongs to the owner it is made with, and freeing it with
// that owner takes it out of the bar.
import { host, subscribe } from '../../core/host.js';

/** @typedef {import('../../reactive/owner.js').Owner} Owner */

/** The primitives' GTK widgets, by the names the host knows. */
/**
 * @typedef {'box' | 'center_box' | 'label' | 'button' | 'image' | 'picture' | 'popover'
 *   | 'scroll' | 'grid' | 'flow' | 'overlay' | 'stack' | 'revealer' | 'separator' | 'level_bar'
 *   | 'spinner' | 'graph' | 'scale' | 'switch' | 'entry'} WidgetType
 */

/** @typedef {import('../../generated/host_functions.js').Geometry} Geometry */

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
    /** @type {Map<string, boolean>} the visibility gates, by name */
    #gates = new Map();
    /** @type {Set<string>} the names holding it shown */
    #holds = new Set();

    /**
     * @param {Owner} owner what frees it
     * @param {WidgetType} type
     * @param {Record<string, unknown>} [props] GObject properties by name, enums by nick
     */
    constructor(owner, type, props = {}) {
        this.type = type;
        /** @type {number} */
        this.id = host.widget(type);
        owner.on_cleanup(() => host.free(this.id));
        // An already disposed owner has freed it by now: nothing to set.
        if (owner.disposed) return;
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

    /**
     * Sets the named visibility gate: the widget is visible while every gate it has is open, so
     * each concern (the `visible` prop, a container's visible children) owns its own and none
     * overwrites another's.
     *
     * @param {string} name
     * @param {boolean} open
     */
    gate(name, open) {
        this.#gates.set(name, open);
        this.#show();
    }

    /**
     * Holds the widget visible, whatever the gates, while any hold is on: `(gates) || holds`.
     *
     * @param {string} name
     * @param {boolean} on
     */
    hold(name, on) {
        if (on) this.#holds.add(name);
        else this.#holds.delete(name);
        this.#show();
    }

    #show() {
        const open = this.#holds.size > 0 || [...this.#gates.values()].every((g) => g);
        this.set('visible', open);
    }

    /** @param {...string} names */
    add_class(...names) {
        if (names.length === 0) return;
        for (const n of names) this.#classes.add(n);
        host.classes(this.id, names, []);
    }

    /** @param {...string} names */
    remove_class(...names) {
        if (names.length === 0) return;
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
     * `select`, `notify::<prop>`) until `owner` goes; returns a function that stops listening
     * sooner.
     *
     * @param {Owner} owner what ends the listening
     * @param {string} event
     * @param {Listener} fn gets the event's payload
     */
    on(owner, event, fn) {
        const handle = subscribe(owner, 'connect', [this.id, event], (_, payload) => fn(payload));
        return () => handle.close();
    }

    /**
     * Emits `event` as a user would; for tests.
     *
     * @param {'clicked' | 'toggle' | 'change' | 'input' | 'submit'} event
     * @param {unknown} [value] the scale's new value, or the entry's text
     */
    emit(event, value = null) {
        host.emit(this.id, event, value);
    }
}
