version_vala = configure_file(
  input: 'version.vala.in',
  output: 'version.vala',
  configuration: {'VERSION': meson.project_version()},
)

# All Vala except main.vala; linked whole into the executable, and into the tests
# (architecture.md, "Source layout and internals").
lunebar_core = static_library(
  'lunebar-core',
  'core/application.vala',
  'core/bar.vala',
  'core/bars.vala',
  'core/errors.vala',
  'core/output.vala',
  'core/outputs.vala',
  version_vala,
  dependencies: deps,
)
# For the tests: the library, its generated header and its dependencies.
lunebar_core_dep = declare_dependency(
  link_with: lunebar_core,
  include_directories: include_directories('.'),
  dependencies: deps,
)

lunebar = executable(
  'lunebar',
  'main.vala',
  link_whole: lunebar_core,
  # GJS resolves the typelib's symbols in the executable itself.
  link_args: '-Wl,--export-dynamic',
  dependencies: deps,
  install: true,
)

test('version', lunebar, args: ['--version'])
