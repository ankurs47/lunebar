// A run of children inside a container (widgets.md, "Structure primitives aren't widgets"): what
// lets `w.each`, `w.show` and `w.match` insert and move widgets in whatever container they sit in.
// A range holds widgets and nested ranges in order; GTK has no placeholder nodes, so a range finds
// its place by the last widget before it.

/**
 * Where a range's widgets go: a container's children.
 *
 * @typedef {object} Host
 * @property {(widget: any, after: any) => void} place puts `widget` right after `after`, or
 *   first when `after` is null, whether or not it's a child yet
 * @property {(widget: any) => void} remove
 */

export class Range {
    /** @type {(any | Range)[]} widgets and nested ranges, in order */
    parts = [];
    /** @type {Range | null} */
    parent = null;

    /** @param {Host} host */
    constructor(host) {
        this.host = host;
    }

    /** @param {any | Range} part a widget or a range */
    append(part) {
        const after = this.last();
        this.parts.push(part);
        if (part instanceof Range) {
            part.parent = this;
            part.place_widgets(after);
        } else {
            this.host.place(part, after);
        }
    }

    /**
     * Replaces the parts: widgets no longer among them leave the container, and the rest are put
     * in order.
     *
     * @param {(any | Range)[]} parts
     */
    set_parts(parts) {
        const old = this.widgets();
        this.parts = parts;
        for (const p of parts) if (p instanceof Range) p.parent = this;
        const kept = new Set(this.widgets());
        for (const w of old) if (!kept.has(w)) this.host.remove(w);
        this.place_widgets(this.before());
    }

    clear() {
        this.set_parts([]);
    }

    /** @returns {any[]} the widgets, nested ranges' included, in order */
    widgets() {
        return this.parts.flatMap((p) => (p instanceof Range ? p.widgets() : [p]));
    }

    /** @param {any} after the widget this range's first widget follows */
    place_widgets(after) {
        let previous = after;
        for (const w of this.widgets()) {
            this.host.place(w, previous);
            previous = w;
        }
    }

    /** The last widget in this range, or else the last before it. */
    last() {
        return this.last_before(this.parts.length);
    }

    /**
     * The last widget before this range in its container, or null when it's first.
     *
     * @returns {any}
     */
    before() {
        return this.parent ? this.parent.last_before(this.parent.parts.indexOf(this)) : null;
    }

    /**
     * @param {number} index the last widget before `parts[index]`
     * @returns {any}
     */
    last_before(index) {
        for (let i = index - 1; i >= 0; i--) {
            const p = this.parts[i];
            if (!(p instanceof Range)) return p;
            const ws = p.widgets();
            if (ws.length > 0) return ws[ws.length - 1];
        }
        return this.before();
    }
}

/**
 * The range a structure primitive (`w.each`, `w.show`) is built into, which the mount always
 * passes.
 *
 * @param {Range | undefined} range
 * @returns {Range}
 */
export function built_into(range) {
    if (!range) throw new Error('a structure primitive is built into a range');
    return range;
}
