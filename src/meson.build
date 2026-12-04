version_vala = configure_file(
  input: 'version.vala.in',
  output: 'version.vala',
  configuration: {'VERSION': meson.project_version()},
)

# The C++ that talks to SpiderMonkey (the version GJS is built against, its Requires.private),
# apart from the Vala, which would otherwise ask valac for a mozjs binding.
module_hook = static_library(
  'lunebar-module-hook',
  'runtime/module_hook.cpp',
  dependencies: [dependency('gjs-1.0'), dependency('mozjs-140')],
)

# Its lint (settings in .clang-tidy), wherever clang-tidy is installed; CI installs it. A test
# rather than a pre-commit hook, since it needs the compile database and the GJS headers.
clang_tidy = find_program('clang-tidy', required: false)
if clang_tidy.found()
  test(
    'clang-tidy',
    clang_tidy,
    args: [
      '-p',
      meson.project_build_root(),
      '--quiet',
      meson.current_source_dir() / 'runtime/module_hook.cpp',
    ],
    suite: 'lint',
    # About 3 s with clang-tidy 23 (tools/ci/pip-build.txt); 21 walks every SpiderMonkey header.
    timeout: 60,
  )
endif

# All Vala except main.vala; linked whole into the executable, and into the tests
# (architecture.md, "Source layout and internals"). Its public symbols are the JS API: valac
# writes them to the GIR, which names no shared library.
lunebar_core = static_library(
  'lunebar-core',
  'api/child.vala',
  'api/jq_program.vala',
  'api/line_stream.vala',
  'api/pick.vala',
  'api/pool.vala',
  'api/watched_file.vala',
  'core/application.vala',
  'core/bar.vala',
  'core/bars.vala',
  'core/css_imports.vala',
  'core/errors.vala',
  'core/file_watch.vala',
  'core/output.vala',
  'core/outputs.vala',
  'core/style_target.vala',
  'core/styles.vala',
  'core/stylesheet.vala',
  'core/theme_pin.vala',
  'core/weak_target.vala',
  'log/log.vala',
  'log/log_filter.vala',
  'log/log_level.vala',
  'log/log_source.vala',
  'log/log_writer.vala',
  'runtime/api_typelib.vala',
  'runtime/engine.vala',
  'runtime/runtime.vala',
  version_vala,
  vala_gir: 'Lunebar-1.0.gir',
  # link_with, so whatever links lunebar-core also gets this library and libmozjs.
  link_with: module_hook,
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
