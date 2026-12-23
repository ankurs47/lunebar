ui_sources = files(
    'src/containers.cpp',
    'src/events.cpp',
    'src/inspect.cpp',
    'src/methods.cpp',
    'src/property_binder.cpp',
    'src/widget_factory.cpp',
)

# `ui` is GTK: the widgets the JS layer builds and the bar's windows. System headers, so Lunebar's
# strict warnings stay on our code only.
gtk_dep = dependency('gtk4', include_type: 'system')
gtkmm_dep = dependency('gtkmm-4.0', include_type: 'system')
# `g_param_value_is_valid` is GLib 2.74.
gobject_dep = dependency('gobject-2.0', version: '>=2.74', include_type: 'system')

ui_deps = [core_dep, contract_dep, gtk_dep, gtkmm_dep, gobject_dep]

ui_lib = static_library(
    'lunebar_ui',
    ui_sources,
    include_directories: lunebar_inc,
    dependencies: ui_deps,
    cpp_args: lunebar_cpp_args,
)

ui_dep = declare_dependency(
    include_directories: lunebar_inc,
    link_with: ui_lib,
    dependencies: ui_deps,
)
