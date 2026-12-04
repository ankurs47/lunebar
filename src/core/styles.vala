namespace Lunebar {
    // Lunebar's CSS on the display (theming.md, "What sits under Lunebar's CSS"): the base
    // stylesheet above gtk.css, then the config's `style` files above it, one provider each, all
    // following the system's colour scheme. A file changing, or one it imports, reloads it in place.
    [GIR (visible = false)]
    public class Styles : Object {
        public const string BASE = "resource:///dev/lunebar/data/style/base.css";
        public const uint BASE_PRIORITY = Gtk.STYLE_PROVIDER_PRIORITY_USER + 1;
        public const uint USER_PRIORITY = Gtk.STYLE_PROVIDER_PRIORITY_USER + 2;

        // Set from GtkSettings by the application.
        public Gtk.InterfaceColorScheme color_scheme { get; set; default = Gtk.InterfaceColorScheme.DEFAULT; }

        private GenericArray<Stylesheet> sheets = new GenericArray<Stylesheet> ();
        private FileWatch watch = new FileWatch ();

        // `style` as the config gives it: paths relative to `config_dir`, or starting with `~`.
        public Styles (StyleTarget target, File config_dir, string[] style, bool base_style) {
            if (base_style) add (new Stylesheet (target, File.new_for_uri (BASE), BASE_PRIORITY));
            foreach (unowned var path in style) {
                add (new Stylesheet (target, resolve (config_dir, path), USER_PRIORITY, config_dir));
            }
            watch.changed.connect (reload);
            watch.watch (watched_files ());
        }

        // A `style` entry as a file: `~` is the home folder, and relative paths are under `config_dir`.
        public static File resolve (File config_dir, string path) {
            if (path == "~") return File.new_for_path (Environment.get_home_dir ());
            if (path.has_prefix ("~/")) return File.new_build_filename (Environment.get_home_dir (), path.substring (2));
            return config_dir.resolve_relative_path (path);
        }

        // The local files whose changes reload a stylesheet; the base, embedded, has none.
        public string[] watched_files () {
            string[] files = {};
            foreach (unowned var sheet in sheets) {
                foreach (unowned var path in sheet.files ()) {
                    if (!(path in files)) files += path;
                }
            }
            return files;
        }

        // Reloads each stylesheet that depends on one of `paths`, then watches what they import now.
        public void reload (string[] paths) {
            foreach (unowned var sheet in sheets) {
                if (depends_on_any (sheet, paths)) sheet.load ();
            }
            watch.watch (watched_files ());
        }

        private void add (Stylesheet sheet) {
            bind_property ("color-scheme", sheet, "color-scheme", BindingFlags.SYNC_CREATE);
            sheet.load ();
            sheets.add (sheet);
        }

        private static bool depends_on_any (Stylesheet sheet, string[] paths) {
            foreach (unowned var path in sheet.files ()) {
                if (path in paths) return true;
            }
            return false;
        }

        public override void dispose () {
            watch.changed.disconnect (reload);
            foreach (unowned var sheet in sheets) sheet.unload ();
            sheets.length = 0;
            base.dispose ();
        }
    }
}
