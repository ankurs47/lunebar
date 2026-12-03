// gtkmm port of tools/bench/gtkmin: a 32 px layer-shell bar per output with a clock label.
// gtk4-layer-shell has no C++ binding, so it is called through the C API on gobj().
#include <gtkmm.h>
#include <gtk4-layer-shell.h>
#include <memory>
#include <vector>

class Bar : public Gtk::Application {
 public:
  Bar() : Gtk::Application("dev.lunebar.bench.mmmin") {}

 protected:
  void on_activate() override {
    auto mons = Gdk::Display::get_default()->get_monitors();
    for (guint i = 0; i < mons->get_n_items(); i++) {
      auto mon = std::dynamic_pointer_cast<Gdk::Monitor>(mons->get_object(i));
      auto win = std::make_unique<Gtk::ApplicationWindow>();
      add_window(*win);
      GtkWindow* w = GTK_WINDOW(win->gobj());
      gtk_layer_init_for_window(w);
      gtk_layer_set_namespace(w, "mmmin");
      gtk_layer_set_monitor(w, mon->gobj());
      for (auto e : {GTK_LAYER_SHELL_EDGE_TOP, GTK_LAYER_SHELL_EDGE_LEFT, GTK_LAYER_SHELL_EDGE_RIGHT})
        gtk_layer_set_anchor(w, e, TRUE);
      gtk_layer_auto_exclusive_zone_enable(w);
      win->set_default_size(-1, 32);
      auto label = std::make_unique<Gtk::Label>();
      win->set_child(*label);
      win->present();
      labels_.push_back(std::move(label));
      windows_.push_back(std::move(win));
    }
    tick();
    Glib::signal_timeout().connect_seconds([this] { return tick(); }, 1);
  }

 private:
  bool tick() {
    auto text = Glib::DateTime::create_now_local().format("%a %-d %b  %H:%M:%S");
    for (auto& l : labels_) l->set_text(text);
    return true;
  }
  std::vector<std::unique_ptr<Gtk::ApplicationWindow>> windows_;
  std::vector<std::unique_ptr<Gtk::Label>> labels_;
};

int main() {
  auto app = Glib::make_refptr_for_instance<Bar>(new Bar());
  return app->run(0, nullptr);
}
