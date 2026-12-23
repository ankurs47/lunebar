app_sources = files(
    'src/app.cpp',
    'src/app_handlers.cpp',
    'src/commands.cpp',
    'src/edit_errors.cpp',
    'src/ipc/client.cpp',
    'src/ipc/instance.cpp',
    'src/ipc/lock.cpp',
    'src/ipc/paths.cpp',
    'src/ipc/protocol.cpp',
    'src/ipc/text.cpp',
)

# `app` is what runs the bar: the runtimes, the bar windows they fill and the host functions that
# tell the app how loading a config went. It reaches the engine only through the factory that
# makes its bridges, so it does not depend on `engine`.
app_lib = static_library(
    'lunebar_app',
    app_sources,
    include_directories: lunebar_inc,
    dependencies: [core_dep, contract_dep, ui_dep, bridge_dep, json_dep],
    cpp_args: lunebar_cpp_args,
)

app_dep = declare_dependency(
    include_directories: lunebar_inc,
    link_with: app_lib,
    dependencies: [core_dep, contract_dep, ui_dep, bridge_dep, json_dep],
)
