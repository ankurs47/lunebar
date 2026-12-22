contract_sources = files(
    'src/engine_host.cpp',
    'src/host_error.cpp',
    'src/js_error.cpp',
    'src/list_diff.cpp',
    'src/module_loader.cpp',
    'src/resource.cpp',
    'src/value.cpp',
)

# `contract` owns the Lunebar host–JS protocol and generated schema types; std-only above `core`.
contract_lib = static_library(
    'lunebar_contract',
    contract_sources,
    include_directories: lunebar_inc,
    dependencies: [core_dep],
    cpp_args: lunebar_cpp_args,
)

contract_dep = declare_dependency(
    include_directories: lunebar_inc,
    link_with: contract_lib,
    dependencies: [core_dep],
)
