namespace Lunebar {
    // Lunebar's CSS on the display (theming.md, "What sits under Lunebar's CSS"), lowest first: the
    // base stylesheet, the default theme's palette, the theme, and the config folder's
    // `style.css`, each above gtk.css and in a provider of its own, all following the system's
    // colour scheme. The palette is always there, so a theme sets only what it changes and the
    // base never meets an undefined colour (GTK then doesn't map the bar). A file changing, or one
    // it imports, reloads it in place; changing `theme` swaps the theme's provider.
    [GIR (visible = false)]
    public class Styles : Object {
        public const string BUILT_IN = "resource:///dev/lunebar/data/";
        public const string BASE = BUILT_IN + "style/base.css";
        public const string PALETTE = BUILT_IN + "themes/default/theme.css";
        public const uint BASE_PRIORITY = Gtk.STYLE_PROVIDER_PRIORITY_USER + 1;
        public const uint PALETTE_PRIORITY = Gtk.STYLE_PROVIDER_PRIORITY_USER + 2;
        public const uint THEME_PRIORITY = Gtk.STYLE_PROVIDER_PRIORITY_USER + 3;
        public const uint USER_PRIORITY = Gtk.STYLE_PROVIDER_PRIORITY_USER + 4;

        // Set from GtkSettings by the application.
        public Gtk.InterfaceColorScheme color_scheme { get; set; default = Gtk.InterfaceColorScheme.DEFAULT; }
        // The theme's name: `themes/<name>/theme.css` in the config folder, else a built-in one.
        public string theme { get; set; default = "default"; }

        private StyleTarget target;
        private File config_dir;
        private Stylesheet? base_sheet;
        private Stylesheet? palette_sheet;
        private Stylesheet? theme_sheet;
        private Stylesheet user_sheet;
        private FileWatch watch = new FileWatch ();

        public Styles (StyleTarget target, File config_dir, string theme, bool base_style) {
            Object (theme: theme);
            this.target = target;
            this.config_dir = config_dir;
            if (base_style) base_sheet = add (File.new_for_uri (BASE), BASE_PRIORITY);
            palette_sheet = add (File.new_for_uri (PALETTE), PALETTE_PRIORITY);
            load_theme ();
            user_sheet = add (config_dir.get_child ("style.css"), USER_PRIORITY, true);
            notify["theme"].connect (switch_theme);
            watch.changed.connect (reload);
            watch.watch (watched_files ());
        }

        // The entry file of the theme `name`, the config folder's before a built-in one; null if
        // neither exists.
        public static File? theme_file (File config_dir, string name) {
            var relative = Path.build_filename ("themes", name, "theme.css");
            var user = config_dir.resolve_relative_path (relative);
            if (user.query_exists ()) return user;
            var built_in = File.new_for_uri (BUILT_IN + relative);
            return built_in.query_exists () ? built_in : null;
        }

        // The local files whose changes reload a stylesheet; built-in ones have none.
        public string[] watched_files () {
            string[] files = {};
            foreach (unowned var sheet in sheets ()) {
                foreach (unowned var path in sheet.files ()) {
                    if (!(path in files)) files += path;
                }
            }
            return files;
        }

        // Reloads each stylesheet that depends on one of `paths`, then watches what they import now.
        public void reload (string[] paths) {
            foreach (unowned var sheet in sheets ()) {
                if (depends_on_any (sheet, paths)) sheet.load ();
            }
            watch.watch (watched_files ());
        }

        // Replaces the theme's stylesheet with `theme`'s; an unknown theme keeps the current one.
        private void switch_theme () {
            load_theme ();
            watch.watch (watched_files ());
        }

        // The theme's stylesheet over the palette; none for the built-in default, which the
        // palette already is.
        private void load_theme () {
            var file = theme_file (config_dir, theme);
            if (file == null) {
                Log.console (LogLevel.ERROR, "config", null, null, 0,
                             "theme '%s': no themes/%s/theme.css in the config folder, and no built-in theme of that name"
                             .printf (theme, theme));
                return;
            }
            if (theme_sheet != null && theme_sheet.file.equal (file)) return;
            if (theme_sheet != null) theme_sheet.unload ();
            theme_sheet = file.get_uri () == PALETTE ? null : add (file, THEME_PRIORITY);
        }

        private Stylesheet add (File file, uint priority, bool optional = false) {
            var sheet = new Stylesheet (target, file, priority, config_dir) { optional = optional };
            bind_property ("color-scheme", sheet, "color-scheme", BindingFlags.SYNC_CREATE);
            sheet.load ();
            return sheet;
        }

        private Stylesheet[] sheets () {
            Stylesheet[] list = {};
            if (base_sheet != null) list += base_sheet;
            if (palette_sheet != null) list += palette_sheet;
            if (theme_sheet != null) list += theme_sheet;
            if (user_sheet != null) list += user_sheet;
            return list;
        }

        private static bool depends_on_any (Stylesheet sheet, string[] paths) {
            foreach (unowned var path in sheet.files ()) {
                if (path in paths) return true;
            }
            return false;
        }

        public override void dispose () {
            watch.changed.disconnect (reload);
            foreach (unowned var sheet in sheets ()) sheet.unload ();
            base_sheet = palette_sheet = theme_sheet = user_sheet = null;
            base.dispose ();
        }
    }
}
