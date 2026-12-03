// Spike: the shape of a Lunebar service in Vala, as GJS sees it through introspection.
namespace Lb {
    // A collection item: a live GObject with a stable id; its properties notify individually.
    public class Device : Object {
        public string id { get; construct; }
        public string name { get; set; }
        public bool connected { get; set; }
        public Device (string id, string name) { Object (id: id, name: name); }
    }

    // What a battery-like source must provide; built-in widgets take any object implementing it.
    public interface BatterySource : Object {
        public abstract bool available { get; }
        public abstract double percent { get; }
    }

    public class Bluetooth : Object {
        static Bluetooth? instance;
        public static Bluetooth get_default () { if (instance == null) instance = new Bluetooth (); return instance; }

        public bool available { get; private set; default = true; }
        public bool powered { get; private set; }
        public ListStore devices { get; default = new ListStore (typeof (Device)); }

        // Setter: returns at once; the property follows when the "daemon" confirms.
        public void set_power (bool on) { Timeout.add (20, () => { powered = on; return Source.REMOVE; }); }

        // Operation: async, throws on failure.
        public async void connect_device (string id) throws IOError {
            Timeout.add (30, connect_device.callback); yield;
            for (uint i = 0; i < devices.get_n_items (); i++) {
                var d = (Device) devices.get_item (i);
                if (d.id == id) { d.connected = true; return; }
            }
            throw new IOError.NOT_FOUND ("bluetooth: connect: no device %s", id);
        }

        public void add (string id, string name) { devices.append (new Device (id, name)); }
    }

    // Vala code (a built-in widget) reading whichever BatterySource it was given.
    public class BatteryReader : Object {
        public static string describe (BatterySource s) {
            return s.available ? "%.0f%%".printf (s.percent) : "unavailable";
        }
    }
}
namespace Lb {
    public interface LevelSource : Object {
        public abstract int level { get; }
    }
    public class Probe : Object {
        // Reads through GObject's generic property machinery instead of the interface getter.
        public static double percent_by_name (Object o) { double v = 0; o.get ("percent", out v); return v; }
        public static int level_via_iface (LevelSource s) { return s.level; }
    }
}
namespace Lb {
    public interface Ratio : Object {
        public abstract double ratio ();            // a plain method, not a property
    }
    public class ValaBattery : Object, BatterySource {   // the interface implemented in Vala
        public bool available { get { return true; } }
        public double percent { get { return 64.0; } }
    }
    public class Probe2 : Object {
        public static double ratio_via_iface (Ratio r) { return r.ratio (); }
        public static double percent_via_iface (BatterySource s) { return s.percent; }
    }
}
namespace Lb {
    public interface OutRatio : Object {
        public abstract void ratio (out double value);    // double through an out-parameter
    }
    public class Probe3 : Object {
        public static double ratio_via_out (OutRatio r) { double v; r.ratio (out v); return v; }
        public static double double_prop (Object o, string name) { Value v = Value (typeof (double)); o.get_property (name, ref v); return v.get_double (); }
    }
}
