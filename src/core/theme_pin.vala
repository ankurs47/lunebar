namespace Lunebar {
    // Pins GTK's built-in theme, so the bar looks the same on every machine and the base stylesheet
    // styles one known theme (theming.md, "What sits under Lunebar's CSS").
    [GIR (visible = false)]
    public class ThemePin {
        // `GTK_THEME` as the bar was started with, for the processes it starts (#29).
        public static string? user_gtk_theme { get; private set; }

        // Takes `GTK_THEME`, which overrides the theme setting, out of the bar's environment. Before
        // GTK starts.
        public static void clear_environment () {
            user_gtk_theme = Environment.get_variable ("GTK_THEME");
            Environment.unset_variable ("GTK_THEME");
        }

        // Once GTK has started.
        public static void apply (Gtk.Settings settings) {
            settings.gtk_theme_name = "Default";
        }
    }
}
