namespace Lunebar {
    // A file to keep reading as it changes (`bar.watch.file`): `changed` once each save has
    // settled, also when the file is created or deleted; `read` reads it on the thread pool, so
    // only the text (or what `pick` reduced it to) reaches JS.
    public class WatchedFile : Object {
        public signal void changed ();

        private FileWatch watch = new FileWatch ();

        public WatchedFile (string path) {
            watch.watch ({ path });
            watch.changed.connect (on_changed);
        }

        // The contents of `path`, or null when it doesn't exist; with `pick`, the contents reduced
        // by that jq program, as JSON.
        public static async string? read (string path, string? pick = null, Cancellable? cancellable = null)
        throws Error {
            return yield Pool.run<string?> (() => read_now (path, pick), cancellable);
        }

        private static string? read_now (string path, string? pick) throws Error {
            uint8[] contents;
            try {
                FileUtils.get_data (path, out contents);
            } catch (FileError.NOENT e) {
                return null;
            }
            if (pick != null) return Pick.apply (pick, contents);
            return ((string) contents).make_valid (contents.length);
        }

        private void on_changed (string[] paths) {
            changed ();
        }

        // Stops watching.
        public void close () {
            watch.changed.disconnect (on_changed);
            watch.watch ({});
        }
    }
}
