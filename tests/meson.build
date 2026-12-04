# Fakes and helpers shared by the unit tests (support/), so tests need no display or compositor.
lunebar_testing = static_library(
  'lunebar-testing',
  'support/fakes.vala',
  'support/testing.vala',
  dependencies: lunebar_core_dep,
)
lunebar_testing_dep = declare_dependency(
  link_with: lunebar_testing,
  include_directories: include_directories('.'),
  dependencies: lunebar_core_dep,
)

# Vala unit tests: one executable per file in unit/.
foreach name : ['output_match', 'bar_spec', 'bars']
  test(
    name.replace('_', '-'),
    executable(
      'test-' + name.replace('_', '-'),
      'unit' / name + '.vala',
      dependencies: lunebar_testing_dep,
    ),
    suite: 'unit',
  )
endforeach

# Bars from command-line specs, driven by the smoke tests in headless Sway (smoke/bars.sh).
executable('bar-host', 'smoke/bar_host.vala', dependencies: lunebar_core_dep)
