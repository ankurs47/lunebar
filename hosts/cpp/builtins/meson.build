# The JS layer (precompiled to QuickJS-ng bytecode) and the CSS embedded in the binary, as a table
# `ModuleLoader` serves as `lunebar:/...`. The generator needs the engine, so `builtins` is built
# after it.
js_dir = meson.project_source_root() / '../../js'
data_dir = meson.project_source_root() / '../../data'
types_dir = meson.project_source_root() / '../../types'

cli11_dep = dependency('CLI11', include_type: 'system', default_options: wrap_opts)

embed_builtins = executable(
    'embed_builtins',
    'tools/embed_builtins.cpp',
    include_directories: lunebar_inc,
    dependencies: [engine_dep, cli11_dep],
    cpp_args: lunebar_cpp_args,
)

embedded_files_cpp = custom_target(
    'embedded_files',
    output: 'embedded_files.cpp',
    depfile: 'embedded_files.cpp.d',
    command: [
        embed_builtins,
        '--js', js_dir,
        '--data', data_dir,
        '--types', types_dir,
        '--out', '@OUTPUT@',
        '--depfile', '@DEPFILE@',
    ],
)

builtins_lib = static_library(
    'lunebar_builtins',
    embedded_files_cpp,
    include_directories: lunebar_inc,
    dependencies: [contract_dep],
    cpp_args: lunebar_cpp_args,
)

builtins_dep = declare_dependency(
    include_directories: lunebar_inc,
    link_with: builtins_lib,
    dependencies: [contract_dep],
)
