namespace Lunebar {
    // A long-running program the bar started, its stdout as lines and its stdin for text
    // (`bar.process`). stderr goes where the bar's goes. `ended` comes once the output has ended
    // and the program has exited, so every line arrives before it; `status` is then set.
    public class Child : LineStream {
        // The exit status, or 128 + the signal that ended it; -1 while running.
        public int status { get; private set; default = -1; }

        private Subprocess process;
        private bool exited;
        private bool output_ended;
        private string? output_error;

        private Child (Subprocess process) {
            base (process.get_stdout_pipe (), process.get_stdin_pipe ());
            this.process = process;
        }

        // Starts `argv` (no shell) in the bar's environment, with `env` ("NAME=value") on top.
        public static Child spawn (string[] argv, string[] env = {}) throws Error {
            var launcher = new SubprocessLauncher (SubprocessFlags.STDIN_PIPE | SubprocessFlags.STDOUT_PIPE);
            launcher.set_environ (environment (Environ.get (), ThemePin.user_gtk_theme, env));
            var child = new Child (launcher.spawnv (argv));
            child.start ();
            child.wait_for_exit.begin ();
            return child;
        }

        // `inherited` with the user's `GTK_THEME` back (the bar dropped it for itself) and `extra`
        // on top.
        [GIR (visible = false)]
        public static string[] environment (string[] inherited, string? gtk_theme, string[] extra) {
            var env = inherited;
            if (gtk_theme != null) env = Environ.set_variable (env, "GTK_THEME", gtk_theme);
            foreach (unowned var pair in extra) {
                var parts = pair.split ("=", 2);
                env = Environ.set_variable (env, parts[0], parts.length > 1 ? parts[1] : "");
            }
            return env;
        }

        // Asks the program to stop (SIGTERM) and stops reading.
        public override void close () {
            if (!exited) process.send_signal (ProcessSignal.TERM);
            base.close ();
        }

        private async void wait_for_exit () {
            try {
                yield process.wait_async (cancellable);
            } catch (Error e) {
                return;
            }
            status = process.get_if_signaled () ? 128 + process.get_term_sig () : process.get_exit_status ();
            exited = true;
            if (output_ended) base.finish (output_error);
        }

        protected override void finish (string? error) {
            output_ended = true;
            output_error = error;
            if (exited) base.finish (error);
        }
    }
}
