/* C port of tools/bench/gtkmin: a 32 px layer-shell bar per output with a clock label. */
#include <gtk/gtk.h>
#include <gtk4-layer-shell.h>

static GPtrArray* labels;

static gboolean tick(gpointer unused) {
  (void)unused;
  GDateTime* now = g_date_time_new_now_local();
  gchar* text = g_date_time_format(now, "%a %-d %b  %H:%M:%S");
  for (guint i = 0; i < labels->len; i++) gtk_label_set_text(g_ptr_array_index(labels, i), text);
  g_free(text);
  g_date_time_unref(now);
  return G_SOURCE_CONTINUE;
}

static void activate(GtkApplication* app, gpointer unused) {
  (void)unused;
  labels = g_ptr_array_new();
  GListModel* mons = gdk_display_get_monitors(gdk_display_get_default());
  for (guint i = 0; i < g_list_model_get_n_items(mons); i++) {
    GdkMonitor* mon = g_list_model_get_item(mons, i);
    GtkWindow* win = GTK_WINDOW(gtk_application_window_new(app));
    gtk_layer_init_for_window(win);
    gtk_layer_set_namespace(win, "cmin");
    gtk_layer_set_monitor(win, mon);
    gtk_layer_set_anchor(win, GTK_LAYER_SHELL_EDGE_TOP, TRUE);
    gtk_layer_set_anchor(win, GTK_LAYER_SHELL_EDGE_LEFT, TRUE);
    gtk_layer_set_anchor(win, GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
    gtk_layer_auto_exclusive_zone_enable(win);
    gtk_window_set_default_size(win, -1, 32);
    GtkWidget* label = gtk_label_new(NULL);
    gtk_window_set_child(win, label);
    gtk_window_present(win);
    g_ptr_array_add(labels, label);
    g_object_unref(mon);
  }
  tick(NULL);
  g_timeout_add_seconds(1, tick, NULL);
}

int main(void) {
  GtkApplication* app = gtk_application_new("dev.lunebar.bench.cmin", G_APPLICATION_DEFAULT_FLAGS);
  g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
  int status = g_application_run(G_APPLICATION(app), 0, NULL);
  g_object_unref(app);
  return status;
}
