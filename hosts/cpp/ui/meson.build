ui_sources = files(
    'src/bar_window.cpp',
)

ui_lib = static_library(
    'lunebar_ui',
    ui_sources,
    include_directories: lunebar_inc,
    dependencies: [core_dep, platform_dep, gtkmm_dep, layer_shell_dep],
    cpp_args: lunebar_cpp_args,
    cpp_pch: use_pch ? 'src/pch.hpp' : [],
)

ui_dep = declare_dependency(
    include_directories: lunebar_inc,
    link_with: ui_lib,
    dependencies: [core_dep, platform_dep, gtkmm_dep, layer_shell_dep],
)
