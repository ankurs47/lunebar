core_sources = files(
    'src/apps.cpp',
    'src/assert.cpp',
    'src/bar_hides.cpp',
    'src/bar_plan.cpp',
    'src/css_imports.cpp',
    'src/environment.cpp',
    'src/error.cpp',
    'src/files.cpp',
    'src/frame_id.cpp',
    'src/http.cpp',
    'src/icons.cpp',
    'src/lines.cpp',
    'src/log.cpp',
    'src/log_filter.cpp',
    'src/path.cpp',
    'src/plot.cpp',
    'src/primitives.cpp',
    'src/secrets.cpp',
    'src/task.cpp',
    'src/text.cpp',
    'src/time.cpp',
    'src/thread_pool.cpp',
)

# `core` is strictly generic, std-only C++23: no GLib, GTK, QuickJS, or Lunebar contract types.
threads_dep = dependency('threads')

core_lib = static_library(
    'lunebar_core',
    core_sources,
    include_directories: lunebar_inc,
    dependencies: [threads_dep],
    cpp_args: lunebar_cpp_args,
)

core_dep = declare_dependency(
    include_directories: lunebar_inc,
    link_with: core_lib,
    dependencies: [threads_dep],
)
