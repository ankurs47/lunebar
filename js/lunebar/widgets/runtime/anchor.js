// A mounted widget's dropdown (dropdowns.md): registered by the widget's name while it lives, and
// on each open a GtkPopover on it under an owner of its own, disposed on close, so a closed
// dropdown holds no widgets and no subscriptions.
import { dropdowns } from '../../helpers/dropdowns.js';
import { Owner } from '../../reactive/owner.js';
import { call } from '../../reactive/task.js';
import { Blueprint } from './blueprint.js';
import { as_spec, auto_align, BUTTONS, height_cap } from './dropdown.js';
import { as_children, box_of, build, DROPDOWN } from './mount.js';
import { class_list } from './props.js';
import { SCROLLS_PAST_LIMIT, Widget } from './widget.js';

/**
 * The widgets whose GTK widget lays its children out with a layout manager. GTK presents a
 * popover again, at its content's new size, only as such an anchor is allocated: on any other
 * (an image, a label) a dropdown keeps the size it opened at and clips what unfolds in it.
 */
const PRESENTS_POPOVERS = new Set(['box', 'button', 'grid', 'overlay']);

/**
 * What takes the common props and goes in the parent: `leaf`, or a box holding it when `bp` has
 * a dropdown and `leaf` can't anchor one.
 *
 * @param {Widget} leaf
 * @param {import('./blueprint.js').Blueprint} bp
 * @param {import('./mount.js').Mount} mount
 */
export function anchor_host(leaf, bp, mount) {
    if (!as_spec(bp.props.dropdown) || PRESENTS_POPOVERS.has(leaf.type)) return leaf;
    const box = mount.widget('box');
    box.add_class('anchor');
    box.place(leaf, null);
    return box;
}

export class Anchor {
    /** @type {Owner | null} the open dropdown's, null while closed */
    #open = null;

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
        /** @type {import('../../helpers/dropdowns.js').Entry} */
        this.entry = {
            name: this.name,
            output: mount.output?.connector ?? null,
            bar: mount.bar,
            open: () => this.open(),
            close: () => this.close(),
        };
        mount.owner.on_cleanup(dropdowns.add(this.entry));
        mount.owner.on_cleanup(() => this.close());
        mount.on(widget, 'notify::visible', () => {
            if (!widget.get('visible')) this.close();
        });
    }

    /** The mouse button that opens it; null for none. */
    get button() {
        return BUTTONS[this.spec.options.button];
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
        // Hiding waits while the dropdown is open, so turning something off from its own dropdown
        // doesn't close it under the pointer (dropdowns.md, "Behaviour").
        this.widget.hold('dropdown', true);
        this.widget.add_class('open');
        const max_height = height_cap(geometry, this.spec.options.max_height);
        const content = owner.run(() => this.#content(owner, max_height));
        // The content function may have closed it (`dd.close()`) or built nothing.
        if (this.#open !== owner) return;
        if (content) owner.run(() => this.#show(content, geometry, max_height, owner));
        else this.close();
    }

    close() {
        const owner = this.#open;
        if (!owner) return;
        this.#open = null;
        owner.dispose();
        this.widget.remove_class('open');
        dropdowns.closed(this.entry);
        if (!this.mount.owner.disposed) this.widget.hold('dropdown', false);
    }

    /**
     * The content function's widgets, as one widget with the class `dropdown_root` (base.css spaces
     * its components by `--dropdown-gap`), and whether it scrolls itself (a `w.panel`); null when
     * it built nothing.
     *
     * @param {Owner} owner
     * @param {number | null} max_height
     * @returns {{ root: Widget, scrolls: boolean } | null}
     */
    #content(owner, max_height) {
        const close = () => this.close();
        owner.provide(DROPDOWN, { close, anchor_owner: this.mount.owner, max_height });
        const mount = this.mount.with_owner(owner);
        const dd = { ...mount.context, close };
        const what = this.name ? `the '${this.name}' dropdown` : 'a dropdown';
        const children = as_children(call(owner, what, this.spec.content, dd), what);
        if (children.length === 0) return null;
        const root =
            children.length === 1 ? build(children[0], mount) : box_of(children, mount, 'vertical');
        root.add_class('dropdown_root');
        return { root, scrolls: children.length === 1 && is_panel(children[0]) };
    }

    /**
     * Puts `content` in a popover on the anchor, in a scrolled window unless it scrolls itself,
     * and shows it.
     *
     * @param {{ root: Widget, scrolls: boolean }} content
     * @param {import('./widget.js').Geometry} geometry
     * @param {number | null} max_height
     * @param {Owner} owner the open dropdown's
     */
    #show(content, geometry, max_height, owner) {
        const { options } = this.spec;
        const popover = new Widget(owner, 'popover', {
            has_arrow: options.arrow,
            position: this.mount.position === 'bottom' ? 'top' : 'bottom',
            halign: this.#align(geometry),
            // Set, so GTK doesn't compute them from the content: a box takes its children's
            // expand, the popover's included, and the anchor would stretch along the bar.
            hexpand: false,
            vexpand: false,
            child: content.scrolls ? content.root : scrolled(owner, content.root, max_height),
        });
        popover.add_class('dropdown', ...(this.name ? [this.name] : []));
        popover.add_class(...class_list(options.class));
        this.widget.place(popover, null);
        // Dismissed by GTK (an outside click, Escape): freed after GTK's hide has finished, not
        // inside it.
        popover.on(owner, 'notify::visible', () => {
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

/**
 * `content` in a scrolled window, `.dropdown_scroll`, that scrolls past `max_height`.
 *
 * @param {Owner} owner
 * @param {Widget} content
 * @param {number | null} max_height
 */
function scrolled(owner, content, max_height) {
    const scroll = new Widget(owner, 'scroll', SCROLLS_PAST_LIMIT);
    scroll.add_class('dropdown_scroll');
    if (max_height !== null) scroll.set('max_content_height', Math.round(max_height));
    scroll.set('child', content);
    return scroll;
}

/**
 * Whether a content child is a `w.panel`, which keeps its header and footer in place and scrolls
 * its body itself.
 *
 * @param {import('./blueprint.js').Child} child
 */
function is_panel(child) {
    return child instanceof Blueprint && child.primitive.type === 'panel';
}
