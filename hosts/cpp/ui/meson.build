ui_sources = files(
    'src/bar_windows.cpp',
    'src/bars.cpp',
    'src/containers.cpp',
    'src/entries.cpp',
    'src/events.cpp',
    'src/geometry.cpp',
    'src/test_support.cpp',
    'src/glyph.cpp',
    'src/graph.cpp',
    'src/icons.cpp',
    'src/inspect.cpp',
    'src/methods.cpp',
    'src/property_binder.cpp',
    'src/styles.cpp',
    'src/stylesheet.cpp',
    'src/wayland.cpp',
    'src/widget_factory.cpp',
)

# `ui` is GTK: the widgets the JS layer builds and the bar's windows. System headers, so Lunebar's
# strict warnings stay on our code only.
gtk_dep = dependency('gtk4', include_type: 'system')
# `CssProvider::load_from_string` is gtkmm 4.12; `sigc::scoped_connection` is libsigc++ 3.6.
gtkmm_dep = dependency('gtkmm-4.0', version: '>=4.12', include_type: 'system')
sigc_dep = dependency('sigc++-3.0', version: '>=3.6', include_type: 'system')
# `Gio::ListModel::get_typed_object` is giomm 2.76.
giomm_dep = dependency('giomm-2.68', version: '>=2.76', include_type: 'system')
# `g_param_value_is_valid` is GLib 2.74.
gobject_dep = dependency('gobject-2.0', version: '>=2.74', include_type: 'system')

layer_shell_dep = dependency('gtk4-layer-shell-0', include_type: 'system')
# `gdk_wayland_monitor_get_wl_output`, to name the compositor's outputs by GDK's connectors.
gtk_wayland_dep = dependency('gtk4-wayland', include_type: 'system')

ui_deps = [
    core_dep,
    contract_dep,
    gtk_dep,
    gtkmm_dep,
    sigc_dep,
    giomm_dep,
    gobject_dep,
    layer_shell_dep,
    gtk_wayland_dep,
]

# The embedded icons (`data/icons/`, shared with the Rust host), compiled into the library. A new
# icon is listed in `icons.gresource.xml`; a test checks that every file there is.
ui_icons = import('gnome').compile_resources(
    'lunebar_icons',
    'icons.gresource.xml',
    source_dir: '../../../data/icons',
    c_name: 'lunebar_icons',
    # Registered once by `register_icons`, not by a constructor that runs before `main`.
    extra_args: ['--manual-register'],
)

ui_lib = static_library(
    'lunebar_ui',
    ui_sources,
    ui_icons,
    include_directories: lunebar_inc,
    dependencies: ui_deps,
    cpp_args: lunebar_cpp_args,
    # The generated resource source is one long string literal.
    c_args: ['-Wno-overlength-strings'],
)

ui_dep = declare_dependency(
    include_directories: lunebar_inc,
    link_with: ui_lib,
    dependencies: ui_deps,
)
