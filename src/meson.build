version_vala = configure_file(
  input: 'version.vala.in',
  output: 'version.vala',
  configuration: {'VERSION': meson.project_version()},
)

# All Vala except main.vala; linked whole into the executable, and into the tests
# (architecture.md, "Source layout and internals"). Its public symbols are the JS API: valac
# writes them to the GIR, which names no shared library.
lunebar_core = static_library(
  'lunebar-core',
  'core/application.vala',
  'core/bar.vala',
  'core/bars.vala',
  'core/errors.vala',
  'core/output.vala',
  'core/outputs.vala',
  'log/call_site.vala',
  'log/log.vala',
  'log/log_domain.vala',
  'log/log_filter.vala',
  'log/log_level.vala',
  'log/log_line.vala',
  'log/log_source.vala',
  'log/log_writer.vala',
  'runtime/api_typelib.vala',
  version_vala,
  vala_gir: 'Lunebar-1.0.gir',
  dependencies: deps,
)

gir_compiler = find_program('gi-compile-repository', 'g-ir-compiler')
lunebar_typelib = custom_target(
  'lunebar-typelib',
  output: 'Lunebar-1.0.typelib',
  command: [
    gir_compiler,
    '--output',
    '@OUTPUT@',
    meson.current_build_dir() / 'Lunebar-1.0.gir',
  ],
  depends: lunebar_core,
)

# The built-in JS, the default config and the typelib, compiled into the binary.
lunebar_resources = gnome.compile_resources(
  'lunebar-resources',
  meson.project_source_root() / 'data/lunebar.gresource.xml',
  source_dir: [meson.project_source_root(), meson.current_build_dir()],
  dependencies: lunebar_typelib,
  c_name: 'lunebar_resources',
)
# A library of its own, since the typelib comes from lunebar-core. Linked whole: the resources
# register from a constructor nothing references.
lunebar_resources_lib = static_library(
  'lunebar-resources',
  lunebar_resources,
  dependencies: deps,
)

# For the tests: the library, its generated header, the resources and the dependencies.
lunebar_core_dep = declare_dependency(
  link_with: lunebar_core,
  link_whole: lunebar_resources_lib,
  include_directories: include_directories('.'),
  dependencies: deps,
)

lunebar = executable(
  'lunebar',
  'main.vala',
  link_whole: [lunebar_core, lunebar_resources_lib],
  # GJS resolves the typelib's symbols in the executable itself.
  link_args: '-Wl,--export-dynamic',
  dependencies: deps,
  install: true,
)

test('version', lunebar, args: ['--version'])
