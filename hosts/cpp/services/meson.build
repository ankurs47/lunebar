services_sources = files(
    'src/caps.cpp',
    'src/feeds.cpp',
    'src/options.cpp',
    'src/published.cpp',
    'src/registry.cpp',
    'src/service.cpp',
)

# `services` is what the built-in services share: the values each publishes to the runtimes
# subscribed to it, its feeds, the registry that makes one on first access, and the capability set.
# The services themselves sit on it, and on `platform`.
services_lib = static_library(
    'lunebar_services',
    services_sources,
    include_directories: lunebar_inc,
    dependencies: [core_dep, contract_dep],
    cpp_args: lunebar_cpp_args,
)

services_dep = declare_dependency(
    include_directories: lunebar_inc,
    link_with: services_lib,
    dependencies: [core_dep, contract_dep],
)
