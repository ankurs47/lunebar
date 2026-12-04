namespace Lunebar {
    // GtkStyleContext is deprecated, but not these display-wide functions, which have no
    // replacement; bound here so valac doesn't warn about the class.
    [CCode (cname = "gtk_style_context_add_provider_for_display", cheader_filename = "gtk/gtk.h")]
    private extern void add_provider_for_display (Gdk.Display display, Gtk.StyleProvider provider, uint priority);
    [CCode (cname = "gtk_style_context_remove_provider_for_display", cheader_filename = "gtk/gtk.h")]
    private extern void remove_provider_for_display (Gdk.Display display, Gtk.StyleProvider provider);

    // Where style providers apply: the display, or a fake in tests.
    [GIR (visible = false)]
    public interface StyleTarget : Object {
        public abstract void add (Gtk.StyleProvider provider, uint priority);
        public abstract void remove (Gtk.StyleProvider provider);
    }

    [GIR (visible = false)]
    public class DisplayStyles : Object, StyleTarget {
        public Gdk.Display display { get; construct; }

        public DisplayStyles (Gdk.Display display) {
            Object (display: display);
        }

        public void add (Gtk.StyleProvider provider, uint priority) {
            add_provider_for_display (display, provider, priority);
        }

        public void remove (Gtk.StyleProvider provider) {
            remove_provider_for_display (display, provider);
        }
    }
}
