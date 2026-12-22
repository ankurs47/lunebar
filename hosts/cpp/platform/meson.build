platform_sources = files(
    'src/glib_scheduler.cpp',
    'src/logging.cpp',
)

platform_lib = static_library(
    'lunebar_platform',
    platform_sources,
    include_directories: lunebar_inc,
    dependencies: [core_dep, glibmm_dep, giomm_dep, sigc_dep, spdlog_dep],
    cpp_args: lunebar_cpp_args,
    cpp_pch: use_pch ? 'src/pch.hpp' : [],
)

platform_dep = declare_dependency(
    include_directories: lunebar_inc,
    link_with: platform_lib,
    dependencies: [core_dep, glibmm_dep, giomm_dep, sigc_dep, spdlog_dep],
)
