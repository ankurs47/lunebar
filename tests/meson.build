# Fakes and helpers shared by the unit tests (support/), so tests need no display or compositor.
lunebar_testing = static_library(
  'lunebar-testing',
  'support/fakes.vala',
  'support/log_capture.vala',
  'support/temp_config.vala',
  'support/testing.vala',
  dependencies: lunebar_core_dep,
)
lunebar_testing_dep = declare_dependency(
  link_with: lunebar_testing,
  include_directories: include_directories('.'),
  dependencies: lunebar_core_dep,
)

# Vala unit tests: one executable per file in unit/.
foreach name : [
  'output_match',
  'bar_spec',
  'bars',
  'log',
  'pool',
  'pick',
  'styles',
  'line_stream',
]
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

# Tests that run JS: like the executable, the whole library and its symbols exported, so GJS
# finds the typelib's symbols.
foreach name : ['api_typelib', 'runtime']
  test(
    name.replace('_', '-'),
    executable(
      'test-' + name.replace('_', '-'),
      'unit' / name + '.vala',
      link_whole: lunebar_core,
      link_args: '-Wl,--export-dynamic',
      dependencies: lunebar_testing_dep,
    ),
    suite: 'unit',
  )
endforeach

# JS tests: modules in js/ run by the real binary's hidden --test entry, so they exercise the
# embedded JS layer as shipped. They need no display.
foreach name : [
  'signals',
  'tasks',
  'sources',
  'async',
  'blueprints',
  'pick',
  'bars',
  'polls',
  'watch',
  'streams',
]
  test(
    'js-' + name,
    lunebar,
    args: ['--test', files('js' / name + '.js')],
    suite: 'js',
  )
endforeach

# JS tests that build GTK widgets: they skip without a display, and CI runs them in headless Sway.
foreach name : ['widgets', 'bar_content']
  test(
    'js-' + name,
    lunebar,
    args: ['--test', files('js' / name + '.js')],
    suite: ['js', 'gtk'],
  )
endforeach

# Bars from command-line specs, driven by the smoke tests in headless Sway (smoke/bars.sh).
executable('bar-host', 'smoke/bar_host.vala', dependencies: lunebar_core_dep)
