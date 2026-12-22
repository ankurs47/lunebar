core_sources = files(
    'src/assert.cpp',
    'src/error.cpp',
    'src/primitives.cpp',
    'src/task.cpp',
    'src/value.cpp',
)

# `core` is strictly std-only: no GLib, GTK, QuickJS, or external dependencies.
core_lib = static_library(
    'lunebar_core',
    core_sources,
    include_directories: lunebar_inc,
    dependencies: [],
    cpp_args: lunebar_cpp_args,
)

core_dep = declare_dependency(
    include_directories: lunebar_inc,
    link_with: core_lib,
)
