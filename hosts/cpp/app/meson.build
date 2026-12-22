app_sources = files(
    'src/main.cpp',
)

lunebar_exe = executable(
    'lunebar',
    app_sources,
    include_directories: lunebar_inc,
    dependencies: [core_dep, platform_dep, ui_dep, bridge_dep, cli11_dep],
    cpp_args: lunebar_cpp_args + ['-DLUNEBAR_VERSION="' + meson.project_version() + '"'],
    install: true,
)
