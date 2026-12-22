testing_sources = files(
    'src/fake_process_executor.cpp',
    'src/fake_scheduler.cpp',
)

testing_lib = static_library(
    'lunebar_testing',
    testing_sources,
    include_directories: lunebar_inc,
    dependencies: [core_dep],
    cpp_args: lunebar_cpp_args,
)

testing_dep = declare_dependency(
    include_directories: lunebar_inc,
    link_with: testing_lib,
    dependencies: [core_dep],
)
