// C++ port of tools/bench/gtkmin: a 32 px layer-shell bar per output with a clock label.
#include <gtk/gtk.h>
#include <gtk4-layer-shell.h>
#include <vector>

static std::vector<GtkLabel*> labels;

static gboolean tick(gpointer) {
  GDateTime* now = g_date_time_new_now_local();
  gchar* text = g_date_time_format(now, "%a %-d %b  %H:%M:%S");
  for (auto* l : labels) gtk_label_set_text(l, text);
  g_free(text);
  g_date_time_unref(now);
  return G_SOURCE_CONTINUE;
}

static void activate(GtkApplication* app, gpointer) {
  GListModel* mons = gdk_display_get_monitors(gdk_display_get_default());
  for (guint i = 0; i < g_list_model_get_n_items(mons); i++) {
    auto* mon = GDK_MONITOR(g_list_model_get_item(mons, i));
    GtkWindow* win = GTK_WINDOW(gtk_application_window_new(app));
    gtk_layer_init_for_window(win);
    gtk_layer_set_namespace(win, "cppmin");
    gtk_layer_set_monitor(win, mon);
    for (auto e : {GTK_LAYER_SHELL_EDGE_TOP, GTK_LAYER_SHELL_EDGE_LEFT, GTK_LAYER_SHELL_EDGE_RIGHT})
      gtk_layer_set_anchor(win, e, TRUE);
    gtk_layer_auto_exclusive_zone_enable(win);
    gtk_window_set_default_size(win, -1, 32);
    GtkWidget* label = gtk_label_new(nullptr);
    gtk_window_set_child(win, label);
    gtk_window_present(win);
    labels.push_back(GTK_LABEL(label));
    g_object_unref(mon);
  }
  tick(nullptr);
  g_timeout_add_seconds(1, tick, nullptr);
}

int main() {
  GtkApplication* app = gtk_application_new("dev.lunebar.bench.cppmin", G_APPLICATION_DEFAULT_FLAGS);
  g_signal_connect(app, "activate", G_CALLBACK(activate), nullptr);
  int status = g_application_run(G_APPLICATION(app), 0, nullptr);
  g_object_unref(app);
  return status;
}
