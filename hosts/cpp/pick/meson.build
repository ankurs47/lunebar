pick_sources = files(
    'src/pick.cpp',
)

# `pick` reduces a large JSON payload with a jq program (libjq), so only the small result reaches
# JS. It is blocking work: run it in a thread-pool job.
jq_dep = dependency('libjq', include_type: 'system')

pick_lib = static_library(
    'lunebar_pick',
    pick_sources,
    include_directories: lunebar_inc,
    dependencies: [jq_dep],
    cpp_args: lunebar_cpp_args,
)

pick_dep = declare_dependency(
    include_directories: lunebar_inc,
    link_with: pick_lib,
    dependencies: [jq_dep],
)
