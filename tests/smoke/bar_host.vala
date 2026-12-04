// Runs Lunebar's bars with specs from the command line, for the smoke tests (bars.sh), until a JS
// config can describe them. One argument per bar:
//   name[,position=top|bottom][,height=N][,margin=N][,margin_top=N][,margin_bottom=N]
//       [,exclusive=true|false][,output=GLOB]
using Lunebar;

BarSpec parse (string arg) throws ConfigError {
    var parts = arg.split (",");
    var spec = new BarSpec (parts[0], (output) => new Gtk.Label (output.to_string ()));
    foreach (unowned var part in parts[1:parts.length]) {
        var kv = part.split ("=", 2);
        if (kv.length != 2) throw new ConfigError.INVALID ("%s: expected key=value", part);
        switch (kv[0]) {
            case "position":
                spec.position = kv[1] == "bottom" ? BarPosition.BOTTOM : BarPosition.TOP;
                break;
            case "height":
                spec.height = int.parse (kv[1]);
                break;
            case "margin":
                var m = int.parse (kv[1]);
                spec.margin_top = spec.margin_right = spec.margin_bottom = spec.margin_left = m;
                break;
            case "margin_top":
                spec.margin_top = int.parse (kv[1]);
                break;
            case "margin_bottom":
                spec.margin_bottom = int.parse (kv[1]);
                break;
            case "exclusive":
                spec.exclusive = kv[1] == "true";
                break;
            case "output":
                spec.output = new GlobMatch (kv[1]);
                break;
            default:
                throw new ConfigError.INVALID ("%s: unknown key", kv[0]);
        }
    }
    return spec;
}

int main (string[] args) {
    BarSpec[] specs = {};
    try {
        foreach (unowned var arg in args[1:args.length]) specs += parse (arg);
    } catch (ConfigError e) {
        printerr ("bar-host: %s\n", e.message);
        return 2;
    }
    return new Lunebar.Application (specs).run (null);
}
