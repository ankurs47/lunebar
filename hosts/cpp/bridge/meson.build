bridge_sources = files(
    'src/resource.cpp',
)

bridge_lib = static_library(
    'lunebar_bridge',
    bridge_sources,
    include_directories: lunebar_inc,
    dependencies: [core_dep, platform_dep, ui_dep, nlohmann_json_dep],
    cpp_args: lunebar_cpp_args,
)

bridge_dep = declare_dependency(
    include_directories: lunebar_inc,
    link_with: bridge_lib,
    dependencies: [core_dep, platform_dep, ui_dep, nlohmann_json_dep],
)
