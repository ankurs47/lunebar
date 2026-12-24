fakes_sources = files(
    'src/fake_object.cpp',
    'src/fake_server.cpp',
    'src/private_bus.cpp',
)

# `fakes` are the fakes `lunebar --test` and the tests share, over `platform`: a private D-Bus
# and the services on it. Tests that only need virtual time use `testing`.
fakes_lib = static_library(
    'lunebar_fakes',
    fakes_sources,
    include_directories: lunebar_inc,
    dependencies: [core_dep, platform_dep],
    cpp_args: lunebar_cpp_args,
)

fakes_dep = declare_dependency(
    include_directories: lunebar_inc,
    link_with: fakes_lib,
    dependencies: [core_dep, platform_dep],
)
