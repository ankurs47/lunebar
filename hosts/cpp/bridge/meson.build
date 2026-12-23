bridge_sources = files(
    'src/bridge.cpp',
    'src/core_handlers.cpp',
    'src/dbus_handlers.cpp',
    'src/geometry_handlers.cpp',
    'src/icon_handlers.cpp',
    'src/io_handlers.cpp',
    'src/ipc_handlers.cpp',
    'src/picture_loader.cpp',
    'src/process_stream.cpp',
    'src/registrar.cpp',
    'src/service_handlers.cpp',
    'src/time_handlers.cpp',
    'src/widget_handlers.cpp',
)

# `bridge` is the host's side of the host-JS protocol: the `u32` handle table, requests and
# subscriptions, and the host functions over typed C++ APIs. It reaches the engine only through
# `contract::Engine`, so it does not depend on `engine`. Widgets come from `ui`.
bridge_lib = static_library(
    'lunebar_bridge',
    bridge_sources,
    include_directories: [lunebar_inc, include_directories('src')],
    dependencies: [core_dep, contract_dep, pick_dep, platform_dep, services_dep, ui_dep],
    cpp_args: lunebar_cpp_args,
)

bridge_dep = declare_dependency(
    include_directories: lunebar_inc,
    link_with: bridge_lib,
    dependencies: [core_dep, contract_dep, pick_dep, platform_dep, services_dep, ui_dep],
)
