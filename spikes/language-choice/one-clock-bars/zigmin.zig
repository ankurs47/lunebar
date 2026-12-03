// Zig port of tools/bench/gtkmin: a 32 px layer-shell bar per output with a clock label.
// Zig 0.16's @cImport fails on GLib/GTK headers, so the few C functions used are declared here.
const Opaque = opaque {};
const P = *Opaque;
extern fn gtk_application_new(id: [*:0]const u8, flags: c_int) P;
extern fn g_application_run(app: P, argc: c_int, argv: ?*anyopaque) c_int;
extern fn g_signal_connect_data(obj: P, sig: [*:0]const u8, cb: *const anyopaque, data: ?*anyopaque, destroy: ?*anyopaque, flags: c_int) c_ulong;
extern fn g_object_unref(obj: ?*anyopaque) void;
extern fn gdk_display_get_default() P;
extern fn gdk_display_get_monitors(d: P) P;
extern fn g_list_model_get_n_items(m: P) c_uint;
extern fn g_list_model_get_item(m: P, i: c_uint) P;
extern fn gtk_application_window_new(app: P) P;
extern fn gtk_window_set_default_size(w: P, width: c_int, height: c_int) void;
extern fn gtk_window_set_child(w: P, child: P) void;
extern fn gtk_window_present(w: P) void;
extern fn gtk_label_new(text: ?[*:0]const u8) P;
extern fn gtk_label_set_text(l: P, text: [*:0]const u8) void;
extern fn gtk_layer_init_for_window(w: P) void;
extern fn gtk_layer_set_namespace(w: P, ns: [*:0]const u8) void;
extern fn gtk_layer_set_monitor(w: P, m: P) void;
extern fn gtk_layer_set_anchor(w: P, edge: c_int, anchor: c_int) void;
extern fn gtk_layer_auto_exclusive_zone_enable(w: P) void;
extern fn g_date_time_new_now_local() P;
extern fn g_date_time_format(t: P, fmt: [*:0]const u8) [*:0]u8;
extern fn g_date_time_unref(t: P) void;
extern fn g_free(p: ?*anyopaque) void;
extern fn g_timeout_add_seconds(s: c_uint, f: *const fn (?*anyopaque) callconv(.c) c_int, data: ?*anyopaque) c_uint;

const EDGE_LEFT = 0;
const EDGE_RIGHT = 1;
const EDGE_TOP = 2;

var labels: [8]P = undefined;
var count: usize = 0;

fn tick(_: ?*anyopaque) callconv(.c) c_int {
    const now = g_date_time_new_now_local();
    const text = g_date_time_format(now, "%a %-d %b  %H:%M:%S");
    for (labels[0..count]) |l| gtk_label_set_text(l, text);
    g_free(text);
    g_date_time_unref(now);
    return 1;
}

fn activate(app: P, _: ?*anyopaque) callconv(.c) void {
    const mons = gdk_display_get_monitors(gdk_display_get_default());
    var i: c_uint = 0;
    while (i < g_list_model_get_n_items(mons) and count < labels.len) : (i += 1) {
        const mon = g_list_model_get_item(mons, i);
        const win = gtk_application_window_new(app);
        gtk_layer_init_for_window(win);
        gtk_layer_set_namespace(win, "zigmin");
        gtk_layer_set_monitor(win, mon);
        for ([_]c_int{ EDGE_TOP, EDGE_LEFT, EDGE_RIGHT }) |e| gtk_layer_set_anchor(win, e, 1);
        gtk_layer_auto_exclusive_zone_enable(win);
        gtk_window_set_default_size(win, -1, 32);
        const label = gtk_label_new(null);
        gtk_window_set_child(win, label);
        gtk_window_present(win);
        labels[count] = label;
        count += 1;
        g_object_unref(mon);
    }
    _ = tick(null);
    _ = g_timeout_add_seconds(1, tick, null);
}

pub fn main() u8 {
    const app = gtk_application_new("dev.lunebar.bench.zigmin", 0);
    _ = g_signal_connect_data(app, "activate", @ptrCast(&activate), null, null, 0);
    const status = g_application_run(app, 0, null);
    g_object_unref(app);
    return @intCast(status);
}
