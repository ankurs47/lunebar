namespace Lunebar {
    // Reports changes to a set of files, including ones that don't exist yet. A save is several
    // events (a write in parts, or a rename over the file), so each file is reported once after
    // its events settle.
    [GIR (visible = false)]
    public class FileWatch : Object {
        // Long enough to cover one save, short enough to feel immediate.
        public const uint SETTLE_MS = 80;

        // One or more of the files changed, was created, replaced or deleted.
        public signal void changed (string[] paths);

        private HashTable<string, FileMonitor> monitors = new HashTable<string, FileMonitor> (str_hash, str_equal);
        private string[] pending = {};
        private uint timer = 0;

        // Watches exactly `paths`: new ones start, ones no longer listed stop.
        public void watch (string[] paths) {
            foreach (var path in monitors.get_keys ()) {
                if (!(path in paths)) remove (path);
            }
            foreach (unowned var path in paths) {
                if (!monitors.contains (path)) add (path);
            }
        }

        public string[] watched () {
            string[] paths = {};
            foreach (unowned var path in monitors.get_keys ()) paths += path;
            return paths;
        }

        private void add (string path) {
            try {
                var monitor = File.new_for_path (path).monitor_file (FileMonitorFlags.WATCH_MOVES);
                monitor.changed.connect (on_event);
                monitors[path] = monitor;
            } catch (Error e) {
                Log.core.failed (e, "can't watch %s", path);
            }
        }

        private void remove (string path) {
            var monitor = monitors[path];
            monitor.changed.disconnect (on_event);
            monitor.cancel ();
            monitors.remove (path);
        }

        private void on_event (FileMonitor monitor, File file, File? other, FileMonitorEvent event) {
            if (event == FileMonitorEvent.ATTRIBUTE_CHANGED) return;
            foreach (unowned var path in monitors.get_keys ()) {
                if (monitors[path] == monitor && !(path in pending)) pending += path;
            }
            if (timer != 0) Source.remove (timer);
            timer = Timeout.add (SETTLE_MS, report_later (this));
        }

        private void report () {
            timer = 0;
            var paths = (owned) pending;
            pending = {};
            changed (paths);
        }

        // Static, so a pending report doesn't keep the watch alive.
        private static SourceFunc report_later (FileWatch watch) {
            var target = new WeakTarget (watch);
            return () => {
                var self = target.get () as FileWatch;
                if (self != null) self.report ();
                return Source.REMOVE;
            };
        }

        public override void dispose () {
            if (timer != 0) Source.remove (timer);
            timer = 0;
            watch ({});
            base.dispose ();
        }
    }
}
