// Whether any of a container's direct children is visible (widgets.md, "Visibility"): what
// `w.group`, `collapsing` and `w.panel`'s body hide or show their empty state by. It wraps the
// container's range host, so the children a `w.each` or `w.show` adds are tracked as they come.

import { State } from '../../reactive/signal.js';

export class ChildVisibility {
    /** True while at least one tracked child is visible. */
    has_visible = new State(false);
    /** @type {Map<import('./widget.js').Widget, () => void>} each child's listener, by child */
    #listeners = new Map();
    /** @type {import('./widget.js').Widget[]} the widgets whose `children` gate it sets */
    #gated = [];

    /**
     * @param {import('../../reactive/owner.js').Owner} owner the container's mount owner: listeners live as
     *   long as it, not as long as whatever effect placed the child (a `w.each` update clears its
     *   own).
     */
    constructor(owner) {
        this.owner = owner;
    }

    /**
     * `host` with each child it places tracked, and untracked as it's removed.
     *
     * @param {import('./range.js').Host} host
     * @returns {import('./range.js').Host}
     */
    host(host) {
        return {
            place: (child, after) => {
                host.place(child, after);
                this.#track(child);
            },
            remove: (child) => {
                this.#untrack(child);
                host.remove(child);
            },
        };
    }

    /** @param {import('./widget.js').Widget} child */
    #track(child) {
        if (!this.#listeners.has(child)) {
            const stop = child.on(this.owner, 'notify::visible', () => this.#update());
            this.#listeners.set(child, stop);
        }
        this.#update();
    }

    /** @param {import('./widget.js').Widget} child */
    #untrack(child) {
        this.#listeners.get(child)?.();
        this.#listeners.delete(child);
        this.#update();
    }

    /**
     * Opens `widget`'s `children` gate while a child is visible, and closes it at once, so the
     * widget stays hidden until one is. It composes with the `visible` prop's own gate. Call it
     * before `apply_common`, which would otherwise show the widget.
     *
     * @param {import('./widget.js').Widget} widget
     */
    gate(widget) {
        widget.gate('children', this.has_visible.peek());
        this.#gated.push(widget);
    }

    // Gates are set at once, not by an effect, so the container is right as its children are placed.
    #update() {
        const any = [...this.#listeners.keys()].some((c) => c.get('visible'));
        this.has_visible.set(any);
        for (const widget of this.#gated) widget.gate('children', any);
    }
}
