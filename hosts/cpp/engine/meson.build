engine_sources = files(
    'src/bytecode.cpp',
    'src/convert.cpp',
    'src/engine_state.cpp',
    'src/errors.cpp',
    'src/host_object.cpp',
    'src/modules.cpp',
    'src/quickjs_engine.cpp',
    'src/runtime.cpp',
)

# `engine` is the only library that includes quickjs: the JS engine behind `contract::Engine`.
engine_lib = static_library(
    'lunebar_engine',
    engine_sources,
    include_directories: lunebar_inc,
    dependencies: [core_dep, contract_dep, quickjs_ng_dep],
    cpp_args: lunebar_cpp_args,
)

engine_dep = declare_dependency(
    include_directories: lunebar_inc,
    link_with: engine_lib,
    dependencies: [core_dep, contract_dep, quickjs_ng_dep],
)
