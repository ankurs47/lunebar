platform_sources = files(
    'src/gio_error.cpp',
    'src/gio_apps.cpp',
    'src/gio_file_watcher.cpp',
    'src/gio_process_executor.cpp',
    'src/gio_socket_connector.cpp',
    'src/dbus/bus.cpp',
    'src/dbus/call.cpp',
    'src/dbus/introspection.cpp',
    'src/dbus/json_proxy.cpp',
    'src/dbus/names.cpp',
    'src/dbus/objects.cpp',
    'src/dbus/properties.cpp',
    'src/dbus/proxy_set.cpp',
    'src/dbus/variant.cpp',
    'src/dbus/watched_proxy.cpp',
    'src/glib_scheduler.cpp',
    'src/libsecret_keyring.cpp',
    'src/posix_secret_files.cpp',
    'src/log_sink.cpp',
    'src/pulse/connection.cpp',
    'src/pulse/convert.cpp',
    'src/soup_http_client.cpp',
    'src/soup_message.cpp',
    'src/soup_websocket_client.cpp',
    'src/wayland/globals.cpp',
    'src/wayland/queue.cpp',
    'src/wayland/registry.cpp',
)

# `platform` is the GLib/GIO glue: it implements `core` interfaces on glibmm/giomm and adds
# the coroutine awaiters. System headers, so Lunebar's strict warnings stay on our code only.
glibmm_dep = dependency('glibmm-2.68', include_type: 'system')
giomm_dep = dependency('giomm-2.68', include_type: 'system')
sigc_dep = dependency('sigc++-3.0', include_type: 'system')

soup_dep = dependency('libsoup-3.0', include_type: 'system')

secret_dep = dependency('libsecret-1', include_type: 'system')

# svc.audio: libpulse on GLib's main loop. PipeWire's pulse server speaks it too.
pulse_dep = dependency('libpulse', include_type: 'system')
pulse_glib_dep = dependency('libpulse-mainloop-glib', include_type: 'system')

# Protocols GTK doesn't bind, on GDK's own Wayland connection.
wayland_dep = dependency('wayland-client', include_type: 'system')

# D-Bus values cross to JS as JSON, in both directions.
json_dep = dependency('nlohmann_json', include_type: 'system', default_options: wrap_opts)

platform_deps = [
    core_dep,
    glibmm_dep,
    giomm_dep,
    sigc_dep,
    soup_dep,
    secret_dep,
    pulse_dep,
    pulse_glib_dep,
    wayland_dep,
    json_dep,
]

platform_lib = static_library(
    'lunebar_platform',
    platform_sources,
    include_directories: lunebar_inc,
    dependencies: platform_deps,
    cpp_args: lunebar_cpp_args,
)

platform_dep = declare_dependency(
    include_directories: lunebar_inc,
    link_with: platform_lib,
    dependencies: platform_deps,
)
