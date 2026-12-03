version_vala = configure_file(
  input: 'version.vala.in',
  output: 'version.vala',
  configuration: {'VERSION': meson.project_version()},
)

lunebar = executable(
  'lunebar',
  'main.vala',
  version_vala,
  dependencies: deps,
  install: true,
)

test('version', lunebar, args: ['--version'])
