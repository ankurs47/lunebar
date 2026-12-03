namespace Lunebar {
    // The display's monitors as a list of Outputs, kept in step with hotplug. Each monitor keeps one
    // Output for as long as it is connected, so consumers can key on it.
    [GIR (visible = false)]
    public class Outputs : Object {
        private ListStore store = new ListStore (typeof (Output));
        private ListModel monitors;

        public ListModel model {
            get { return store; }
        }

        public Outputs (Gdk.Display display) {
            monitors = display.get_monitors ();
            monitors.items_changed.connect (mirror);
            mirror (0, 0, monitors.get_n_items ());
        }

        private void mirror (uint position, uint removed, uint added) {
            var outputs = new Object[added];
            for (uint i = 0; i < added; i++) {
                outputs[i] = new Output.for_monitor ((Gdk.Monitor) monitors.get_item (position + i));
            }
            store.splice (position, removed, outputs);
        }
    }
}
