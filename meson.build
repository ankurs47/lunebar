project(
  'lunebar',
  # C++ only for the one file that talks to SpiderMonkey (src/runtime/module_hook.cpp).
  ['vala', 'c', 'cpp'],
  version: '0.0.0',
  license: 'MIT',
  meson_version: '>= 1.4',
  default_options: ['cpp_std=c++20'],
)

# valac's own warnings fail the build; the C it generates is noisy, so C warnings are off.
add_project_arguments('--fatal-warnings', '--enable-checking', language: 'vala')
# Without a target, valac binds GLib's pre-2.70 API and flags its deprecated names.
add_project_arguments('--target-glib=2.80', language: 'vala')
add_project_arguments('-w', language: 'c')
# What valac's generated C logs itself (a failed precondition) is source `core` (diagnostics.md).
add_project_arguments('-DG_LOG_DOMAIN="Lunebar-core"', language: 'c')
# Bindings Lunebar writes itself, for libraries that ship none (libgjs, libgirepository).
add_project_arguments(
  '--vapidir',
  meson.project_source_root() / 'vapi',
  language: 'vala',
)

deps = [
  dependency('glib-2.0'),
  dependency('gobject-2.0'),
  dependency('gio-2.0'),
  # UnixSocketAddress, for bar.socket.
  dependency('gio-unix-2.0'),
  dependency('gtk4'),
  dependency('gtk4-layer-shell-0'),
  dependency('libsoup-3.0'),
  dependency('gjs-1.0'),
  dependency('girepository-2.0'),
  # 1.7 made separate jq_states safe to use on separate threads (pick, on the thread pool).
  dependency('libjq', version: '>= 1.7'),
]

gnome = import('gnome')

subdir('src')
subdir('tests')
