namespace Lunebar {
    // GtkInterfaceColorScheme (GTK 4.20), value for value. GTK's type isn't named in Vala: the
    // gtk4.vapi bundled with valac on Ubuntu 26.04 predates it, so its properties are set by name.
    [GIR (visible = false)]
    public enum ColorScheme {
        UNSUPPORTED,
        DEFAULT,
        DARK,
        LIGHT
    }

    // One CSS file in a provider of its own, at one priority (theming.md). Each load parses into a
    // new provider, which replaces the old one only if it parsed; the first load applies even with
    // errors, as there is nothing to keep. Errors are logged at their file and line.
    [GIR (visible = false)]
    public class Stylesheet : Object {
        public File file { get; construct; }
        public uint priority { get; construct; }
        // Files under it are named relative to it in messages: the config folder.
        public File? root { get; construct; }
        // Which `@media (prefers-color-scheme)` branch applies; follows the system's (Styles).
        public ColorScheme color_scheme { get; set; default = ColorScheme.DEFAULT; }
        // The last load had errors and an older provider is still in place.
        public bool stale { get; private set; }
        // A missing file is no error: it applies nothing until it's created (`style.css`).
        public bool optional { get; set; }

        private StyleTarget target;
        private Gtk.CssProvider? provider;

        public Stylesheet (StyleTarget target, File file, uint priority, File? root = null) {
            Object (file: file, priority: priority, root: root);
            this.target = target;
        }

        construct {
            notify["color-scheme"].connect (apply_color_scheme);
        }

        // Parses the file and applies it if it parsed, or if nothing was applied before; returns
        // whether it parsed.
        public bool load () {
            if (optional && !file.query_exists ()) {
                unload ();
                return true;
            }
            var next = new Gtk.CssProvider ();
            next.set ("prefers-color-scheme", color_scheme);
            var errors = new CssErrors (file);
            var id = next.parsing_error.connect (errors.add);
            next.load_from_file (file);
            next.disconnect (id);
            errors.log (root);
            stale = !errors.empty && provider != null;
            if (stale) {
                Log.console (LogLevel.WARN, "config", null, null, 0,
                             "%s: keeping the previous styles until it parses".printf (display_name (file, root)));
            } else {
                replace (next);
            }
            return errors.empty;
        }

        // Takes the provider off the display.
        public void unload () {
            if (provider != null) target.remove (provider);
            provider = null;
            stale = false;
        }

        // Every file whose change should reload this one: itself and what it imports.
        public string[] files () {
            return CssImports.closure (file);
        }

        private void replace (Gtk.CssProvider next) {
            unload ();
            provider = next;
            target.add (provider, priority);
        }

        private void apply_color_scheme () {
            if (provider != null) provider.set ("prefers-color-scheme", color_scheme);
        }

        public override void dispose () {
            unload ();
            base.dispose ();
        }

        // `file`'s path relative to `root` when it's inside it (`widgets.css`).
        internal static string display_name (File file, File? root) {
            var relative = root != null ? root.get_relative_path (file) : null;
            return relative ?? file.get_path () ?? file.get_uri ();
        }
    }

    // The parse errors of one load.
    private class CssErrors {
        private class Entry {
            public File file;
            public int line;
            public string message;
        }

        private File file;
        private GenericArray<Entry> entries = new GenericArray<Entry> ();

        public bool empty {
            get { return entries.length == 0; }
        }

        public CssErrors (File file) {
            this.file = file;
        }

        public void add (Gtk.CssSection section, Error error) {
            entries.add (new Entry () {
                file = section.get_file () ?? file,
                // GTK counts lines from 0.
                line = (int) section.get_start_location ().lines + 1,
                message = error.message,
            });
        }

        public void log (File? root) {
            foreach (unowned var e in entries) {
                Log.console (LogLevel.ERROR, "config", null, Stylesheet.display_name (e.file, root), e.line, e.message);
            }
        }
    }
}
