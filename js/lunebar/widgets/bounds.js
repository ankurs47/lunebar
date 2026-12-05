// The `min` and `max` of a ranged widget (`w.progress`, `w.slider`), kept in JS and applied to two
// GTK properties in an order GTK accepts: GTK clamps each end to the other as it's set.

export class Bounds {
    /**
     * @param {import('./widget.js').Widget} widget
     * @param {string} lower its property for `min`
     * @param {string} upper its property for `max`
     * @param {number} max the default `max`; `min` is 0
     */
    constructor(widget, lower, upper, max) {
        this.widget = widget;
        this.lower = lower;
        this.upper = upper;
        this.min = 0;
        this.max = max;
        this.apply();
    }

    /** @param {number} v */
    set_min(v) {
        this.min = v;
        this.apply();
    }

    /** @param {number} v */
    set_max(v) {
        this.max = v;
        this.apply();
    }

    /** @param {number} v the value clamped into the range */
    clamp(v) {
        return Math.min(Math.max(v, this.min), Math.max(this.min, this.max));
    }

    // Moving up, the top goes first; moving down, the bottom.
    apply() {
        const high = Math.max(this.min, this.max);
        if (this.min > this.widget.get(this.upper)) {
            this.widget.set(this.upper, high);
            this.widget.set(this.lower, this.min);
        } else {
            this.widget.set(this.lower, this.min);
            this.widget.set(this.upper, high);
        }
    }
}
