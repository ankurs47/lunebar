// Whether any of a container's direct children is visible (widgets.md, "Visibility"): what
// `w.group`, `collapsing` and `w.panel`'s body hide or show their empty state by. It wraps the
// container's range host, so the children a `w.each` or `w.show` adds are tracked as they come.

import { State } from '../signal.js';
import { bind, bind_prop } from './bind.js';

export class ChildVisibility {
    /** True while at least one tracked child is visible. */
    has_visible = new State(false);
    /** @type {Map<import('./widget.js').Widget, () => void>} each child's listener, by child */
    #listeners = new Map();

    /**
     * @param {import('../owner.js').Owner} owner the container's mount owner: listeners live as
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
            const stop = this.owner.run(() => child.on('notify::visible', () => this.#update()));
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
     * Shows `widget` while `bp`'s `visible` prop holds, when given, and a child is visible. Call
     * it once the children are placed, so the first build shows at once.
     *
     * @param {import('./widget.js').Widget} widget
     * @param {import('./blueprint.js').Blueprint} bp
     * @param {import('./mount.js').Mount} mount
     */
    show_while(widget, bp, mount) {
        const wanted = new State(true);
        bind_prop(bp, 'visible', mount, (v) => wanted.set(v === true));
        const shown = () => wanted.get() && this.has_visible.get();
        bind(mount.owner, shown, (v) => widget.set('visible', v), `w.${bp.primitive.type}`);
    }

    #update() {
        this.has_visible.set([...this.#listeners.keys()].some((c) => c.get('visible')));
    }
}
