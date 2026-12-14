// A mounted widget's dropdown (dropdowns.md): registered by the widget's name while it lives, and
// on each open a GtkPopover on it under an owner of its own, disposed on close, so a closed
// dropdown holds no widgets and no subscriptions.
import { dropdowns } from '../dropdowns.js';
import { Owner } from '../owner.js';
import { call } from '../task.js';
import { auto_align, BUTTONS, height_cap } from './dropdown.js';
import { as_children, box_of, build } from './mount.js';
import { class_list } from './props.js';
import { with_status_line } from './status_line.js';
import { SCROLLS_PAST_LIMIT, Widget } from './widget.js';

export class Anchor {
    /** @type {Owner | null} the open dropdown's, null while closed */
    #open = null;
    /** The `visible` prop's value, applied once the dropdown closes. */
    #wanted = true;

    /**
     * @param {Widget} widget
     * @param {import('./blueprint.js').Blueprint} bp
     * @param {import('./dropdown.js').DropdownSpec} spec
     * @param {import('./mount.js').Mount} mount
     */
    constructor(widget, bp, spec, mount) {
        this.widget = widget;
        this.spec = spec;
        this.mount = mount;
        this.name = typeof bp.props.name === 'string' ? bp.props.name : null;
        /** @type {import('../dropdowns.js').Entry} */
        this.entry = {
            name: this.name,
            output: mount.output?.connector ?? null,
            bar: mount.bar,
            open: () => this.open(),
            close: () => this.close(),
        };
        mount.owner.on_cleanup(dropdowns.add(this.entry));
        mount.owner.on_cleanup(() => this.close());
        widget.on('notify::visible', () => {
            if (!widget.get('visible')) this.close();
        });
    }

    /** The mouse button that opens it; null for none. */
    get button() {
        return BUTTONS[this.spec.options.button];
    }

    /**
     * The `visible` prop: hiding waits while the dropdown is open, so turning something off from
     * its own dropdown doesn't close it under the pointer.
     *
     * @param {boolean} visible
     */
    show(visible) {
        this.#wanted = visible;
        this.widget.set('visible', visible || this.#open !== null);
    }

    toggle() {
        if (this.#open) this.close();
        else this.open();
    }

    /** Opens it, unless it's open or the anchor isn't shown: a popover needs a shown anchor. */
    open() {
        if (this.#open || this.mount.owner.disposed) return;
        const geometry = this.widget.geometry();
        if (!geometry) return;
        dropdowns.opened(this.entry);
        const owner = new Owner(this.mount.owner);
        this.#open = owner;
        this.widget.add_class('open');
        const content = owner.run(() => this.#content(owner));
        // The content function may have closed it (`dd.close()`) or built nothing.
        if (this.#open !== owner) return;
        if (content) owner.run(() => this.#show(content, geometry, owner));
        else this.close();
    }

    close() {
        const owner = this.#open;
        if (!owner) return;
        this.#open = null;
        owner.dispose();
        this.widget.remove_class('open');
        dropdowns.closed(this.entry);
        if (!this.#wanted && !this.mount.owner.disposed) this.widget.set('visible', false);
    }

    /**
     * The content function's widgets, as one widget with the class `dropdown_root` (base.css spaces
     * its components by `--dropdown-gap`); null when it built nothing.
     *
     * @param {Owner} owner
     * @returns {Widget | null}
     */
    #content(owner) {
        const close = () => this.close();
        const mount = this.mount.with_owner(owner, { close, anchor_owner: this.mount.owner });
        const dd = { ...mount.context, close };
        const what = this.name ? `the '${this.name}' dropdown` : 'a dropdown';
        const children = as_children(call(owner, what, this.spec.content, dd), what);
        if (children.length === 0) return null;
        const root =
            children.length === 1
                ? build(with_status_line(children[0]), mount)
                : box_of(children, mount, 'vertical');
        root.add_class('dropdown_root');
        return root;
    }

    /**
     * Puts `content` in a scrolled window in a popover on the anchor, and shows it.
     *
     * @param {Widget} content
     * @param {import('./widget.js').Geometry} geometry
     * @param {Owner} owner the open dropdown's
     */
    #show(content, geometry, owner) {
        const { options } = this.spec;
        const scroll = new Widget('scroll', SCROLLS_PAST_LIMIT);
        scroll.add_class('dropdown_scroll');
        const cap = height_cap(geometry, options.max_height);
        if (cap !== null) scroll.set('max_content_height', Math.round(cap));
        scroll.set('child', content);
        const popover = new Widget('popover', {
            has_arrow: options.arrow,
            position: this.mount.position === 'bottom' ? 'top' : 'bottom',
            halign: this.#align(geometry),
            // Set, so GTK doesn't compute them from the content: a box takes its children's
            // expand, the popover's included, and the anchor would stretch along the bar.
            hexpand: false,
            vexpand: false,
            child: scroll,
        });
        popover.add_class('dropdown', ...(this.name ? [this.name] : []));
        popover.add_class(...class_list(options.class));
        this.widget.place(popover, null);
        // Dismissed by GTK (an outside click, Escape): freed after GTK's hide has finished, not
        // inside it.
        popover.on('notify::visible', () => {
            if (popover.get('visible')) return;
            const timer = setTimeout(() => {
                if (this.#open === owner) this.close();
            }, 0);
            owner.on_cleanup(() => clearTimeout(timer));
        });
        popover.set('visible', true);
    }

    /**
     * @param {import('./widget.js').Geometry} geometry
     * @returns {'start' | 'center' | 'end'}
     */
    #align(geometry) {
        const { align } = this.spec.options;
        if (align !== 'auto') return align;
        return auto_align(geometry.x + geometry.width / 2, geometry.window_width);
    }
}
