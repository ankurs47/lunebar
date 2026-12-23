project(
    'lunebar',
    'cpp',
    'c',
    version: '0.3.0',
    license: 'MIT',
    meson_version: '>=1.3.0',
    default_options: [
        'cpp_std=c++23',
        'c_std=c11',
        'warning_level=3',
        'werror=true',
        'buildtype=debugoptimized',
    ],
)

cpp = meson.get_compiler('cpp')
fs = import('fs')

# Verify hosts/cpp/CONTRACT_VERSION agrees with contract/VERSION when inside the monorepo.
contract_pin_file = meson.current_source_dir() / 'CONTRACT_VERSION'
contract_ver_file = meson.current_source_dir() / '../../contract/VERSION'
if fs.exists(contract_ver_file)
    pinned = fs.read(contract_pin_file).strip()
    actual = fs.read(contract_ver_file).strip()
    if pinned != actual
        error(f'hosts/cpp/CONTRACT_VERSION (@pinned@) disagrees with contract/VERSION (@actual@)')
    endif
endif

lunebar_cpp_args = cpp.get_supported_arguments([
    '-Wshadow',
    '-Wconversion',
    '-Wnon-virtual-dtor',
    '-Wpedantic',
])

if get_option('hardening')
    if cpp.compiles('#include <vector>\n#ifdef _LIBCPP_VERSION\nint ok;\n#else\n#error not_libcpp\n#endif',
                    name: 'libc++ detection')
        lunebar_cpp_args += ['-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE']
    else
        lunebar_cpp_args += ['-D_GLIBCXX_ASSERTIONS']
    endif
endif

# Enable C++23 <stacktrace> in core assertion handler when the toolchain links it cleanly.
stacktrace_code = '''
#include <stacktrace>
#include <string>
int main() { return std::to_string(std::stacktrace::current()).empty() ? 0 : 1; }
'''
if cpp.links(stacktrace_code, name: 'std::stacktrace without extra libs')
    lunebar_cpp_args += ['-DLUNEBAR_HAS_STD_STACKTRACE=1']
elif cpp.links(stacktrace_code, args: ['-lstdc++exp'], name: 'std::stacktrace with -lstdc++exp')
    lunebar_cpp_args += ['-DLUNEBAR_HAS_STD_STACKTRACE=1']
    add_project_link_arguments('-lstdc++exp', language: 'cpp')
endif

lunebar_inc = include_directories('include')

# Third-party subproject defaults: keep strict -Werror on Lunebar code only.
wrap_opts = ['werror=false', 'warning_level=0']

# System quickjs-ng linked shared, else the pinned wrap built shared. Fedora ships a CMake package named
# `qjs`, other distros a `quickjs-ng.pc`; Ubuntu 26.04 has neither, so it takes the wrap.
quickjs_ng_dep = dependency(
    'quickjs-ng',
    'qjs',
    static: false,
    include_type: 'system',
    fallback: ['quickjs-ng', 'quickjs_ng_dep'],
    default_options: wrap_opts,
)

# Strict layer DAG: core (generic std-only) -> contract (std-only Lunebar protocol) & testing;
# platform (GLib/GIO glue) sits on core.
subdir('core')
subdir('contract')
subdir('engine')
subdir('builtins')
subdir('testing')
subdir('platform')
subdir('fakes')
subdir('services')
subdir('pick')
subdir('ui')
subdir('bridge')
subdir('app')
subdir('main')

if get_option('tests')
    catch2_dep = dependency(
        'catch2-with-main',
        include_type: 'system',
        default_options: wrap_opts + ['tests=false'],
    )

    core_test_exe = executable(
        'core_test',
        'core/tests/apps_test.cpp',
        'core/tests/bar_hides_test.cpp',
        'core/tests/bar_plan_test.cpp',
        'core/tests/core_test.cpp',
        'core/tests/css_imports_test.cpp',
        'core/tests/environment_test.cpp',
        'core/tests/text_path_test.cpp',
        'core/tests/files_test.cpp',
        'core/tests/frame_id_test.cpp',
        'core/tests/http_test.cpp',
        'core/tests/icons_test.cpp',
        'core/tests/lines_test.cpp',
        'core/tests/log_filter_test.cpp',
        'core/tests/lookup_test.cpp',
        'core/tests/plot_test.cpp',
        'core/tests/reload_state_test.cpp',
        'core/tests/secrets_test.cpp',
        'core/tests/time_test.cpp',
        include_directories: lunebar_inc,
        dependencies: [core_dep, testing_dep, catch2_dep],
        cpp_args: lunebar_cpp_args,
    )
    test('core_tests', core_test_exe)

    contract_test_exe = executable(
        'contract_test',
        'contract/tests/contract_test.cpp',
        'contract/tests/engine_contract_test.cpp',
        include_directories: lunebar_inc,
        dependencies: [contract_dep, testing_dep, catch2_dep],
        cpp_args: lunebar_cpp_args,
    )
    test('contract_tests', contract_test_exe)

    engine_test_exe = executable(
        'engine_test',
        'engine/tests/engine_test.cpp',
        'engine/tests/builtins_test.cpp',
        include_directories: lunebar_inc,
        dependencies: [engine_dep, builtins_dep, catch2_dep],
        cpp_args: lunebar_cpp_args,
    )
    test('engine_tests', engine_test_exe)

    bridge_test_exe = executable(
        'bridge_test',
        'bridge/tests/bridge_test.cpp',
        'bridge/tests/ipc_handlers_test.cpp',
        include_directories: lunebar_inc,
        dependencies: [bridge_dep, engine_dep, testing_dep, catch2_dep],
        cpp_args: lunebar_cpp_args,
    )
    test('bridge_tests', bridge_test_exe)

    pick_test_exe = executable(
        'pick_test',
        'pick/tests/pick_test.cpp',
        include_directories: lunebar_inc,
        dependencies: [pick_dep, catch2_dep],
        cpp_args: lunebar_cpp_args,
    )
    test('pick_tests', pick_test_exe)

    ui_test_exe = executable(
        'ui_test',
        'ui/tests/ui_main.cpp',
        'ui/tests/bar_windows_test.cpp',
        'ui/tests/bars_test.cpp',
        'ui/tests/events_test.cpp',
        'ui/tests/geometry_test.cpp',
        'ui/tests/graph_test.cpp',
        'ui/tests/icons_test.cpp',
        'ui/tests/property_binder_test.cpp',
        'ui/tests/styles_test.cpp',
        include_directories: lunebar_inc,
        dependencies: [ui_dep, testing_dep, dependency('catch2')],
        cpp_args: lunebar_cpp_args + [
            '-DLUNEBAR_ICON_DIR="@0@"'.format(meson.project_source_root() / '../../data/icons'),
        ],
    )
    # Needs a display: it skips (77) outside tools/bench/run.sh.
    test('ui_tests', ui_test_exe)

    widgets_test_exe = executable(
        'widgets_test',
        'ui/tests/ui_main.cpp',
        'bridge/tests/widgets_test.cpp',
        include_directories: [lunebar_inc, include_directories('bridge/src')],
        dependencies: [bridge_dep, engine_dep, testing_dep, dependency('catch2')],
        cpp_args: lunebar_cpp_args,
    )
    test('widgets_tests', widgets_test_exe)

    main_test_exe = executable(
        'main_test',
        'main/src/audio_fake.cpp',
        'main/src/battery_fake.cpp',
        'main/src/bluetooth_fake.cpp',
        'main/src/brightness_fake.cpp',
        'main/src/compositor_fake.cpp',
        'main/src/location_fake.cpp',
        'main/src/media_fake.cpp',
        'main/src/msg.cpp',
        'main/src/network_fake.cpp',
        'main/src/power_fake.cpp',
        'main/src/init.cpp',
        'main/src/secret.cpp',
        'main/src/sensors_fake.cpp',
        'main/src/service_fakes.cpp',
        'main/src/system_fake.cpp',
        'main/src/tray_fake.cpp',
        'main/tests/audio_fake_test.cpp',
        'main/tests/battery_fake_test.cpp',
        'main/tests/bluetooth_fake_test.cpp',
        'main/tests/brightness_fake_test.cpp',
        'main/tests/compositor_fake_test.cpp',
        'main/tests/location_fake_test.cpp',
        'main/tests/media_fake_test.cpp',
        'main/tests/msg_test.cpp',
        'main/tests/network_fake_test.cpp',
        'main/tests/power_fake_test.cpp',
        'main/tests/init_test.cpp',
        'main/tests/secret_test.cpp',
        'main/tests/sensors_fake_test.cpp',
        'main/tests/service_fakes_test.cpp',
        'main/tests/system_fake_test.cpp',
        'main/tests/tray_fake_test.cpp',
        include_directories: lunebar_inc,
        dependencies: [app_dep, cli11_dep, services_dep, testing_dep, catch2_dep],
        cpp_args: lunebar_cpp_args,
    )
    test('main_tests', main_test_exe)

    services_test_exe = executable(
        'services_test',
        'services/tests/audio_convert_test.cpp',
        'services/tests/audio_pulse_test.cpp',
        'services/tests/audio_service_test.cpp',
        'services/tests/audio_tables_test.cpp',
        'services/tests/audio_writes_test.cpp',
        'services/tests/battery_convert_test.cpp',
        'services/tests/battery_service_test.cpp',
        'services/tests/battery_upower_test.cpp',
        'services/tests/bluetooth_bluez_test.cpp',
        'services/tests/bluetooth_convert_test.cpp',
        'services/tests/bluetooth_service_test.cpp',
        'services/tests/brightness_backlight_test.cpp',
        'services/tests/brightness_ddc_test.cpp',
        'services/tests/brightness_displays_test.cpp',
        'services/tests/brightness_service_test.cpp',
        'services/tests/caps_test.cpp',
        'services/tests/compositor_refetch_test.cpp',
        'services/tests/compositor_start_test.cpp',
        'services/tests/compositor_test.cpp',
        'services/tests/feeds_test.cpp',
        'services/tests/hyprland_backend_test.cpp',
        'services/tests/generic_live_test.cpp',
        'services/tests/generic_model_test.cpp',
        'services/tests/hyprland_model_test.cpp',
        'services/tests/niri_backend_test.cpp',
        'services/tests/niri_model_test.cpp',
        'services/tests/sway_backend_test.cpp',
        'services/tests/sway_model_test.cpp',
        'services/tests/location_geoclue_test.cpp',
        'services/tests/location_locator_test.cpp',
        'services/tests/location_service_test.cpp',
        'services/tests/location_zones_test.cpp',
        'services/tests/media_model_test.cpp',
        'services/tests/media_mpris_test.cpp',
        'services/tests/media_service_test.cpp',
        'services/tests/network_manager_test.cpp',
        'services/tests/network_model_test.cpp',
        'services/tests/network_profiles_test.cpp',
        'services/tests/network_rates_test.cpp',
        'services/tests/network_service_test.cpp',
        'services/tests/network_waits_test.cpp',
        'services/tests/power_daemons_test.cpp',
        'services/tests/power_profiles_test.cpp',
        'services/tests/power_service_test.cpp',
        'services/tests/published_test.cpp',
        'services/tests/registry_test.cpp',
        'services/tests/sensors_hwmon_test.cpp',
        'services/tests/sensors_service_test.cpp',
        'services/tests/setter_test.cpp',
        'services/tests/system_proc_test.cpp',
        'services/tests/system_reading_test.cpp',
        'services/tests/system_service_test.cpp',
        'services/tests/tray_host_test.cpp',
        'services/tests/tray_model_test.cpp',
        'services/tests/tray_service_test.cpp',
        'services/tests/tray_watcher_test.cpp',
        include_directories: lunebar_inc,
        dependencies: [services_dep, fakes_dep, testing_dep, catch2_dep],
        cpp_args: lunebar_cpp_args,
    )
    # The services' tests talk to a private bus through GIO, as the platform's do.
    test(
        'services_tests',
        services_test_exe,
        env: {
            'TSAN_OPTIONS': 'suppressions=' + meson.current_source_dir() / 'tools/tsan.supp',
            'LSAN_OPTIONS': 'suppressions=' + meson.current_source_dir() / 'tools/lsan.supp',
        },
    )

    app_test_exe = executable(
        'app_test',
        'ui/tests/ui_main.cpp',
        'app/tests/app_test.cpp',
        include_directories: lunebar_inc,
        dependencies: [app_dep, engine_dep, testing_dep, dependency('catch2')],
        cpp_args: lunebar_cpp_args,
    )
    # Needs a display, like the widget tests.
    test('app_tests', app_test_exe)

    # The socket, lock and command line protocol need no display.
    ipc_test_exe = executable(
        'ipc_test',
        'app/tests/ipc_test.cpp',
        'app/tests/ipc_text_test.cpp',
        'app/tests/edit_errors_test.cpp',
        include_directories: lunebar_inc,
        dependencies: [app_dep, testing_dep, catch2_dep],
        cpp_args: lunebar_cpp_args,
    )
    test('ipc_tests', ipc_test_exe)

    platform_test_exe = executable(
        'platform_test',
        'platform/tests/platform_test.cpp',
        'platform/tests/png_test.cpp',
        'platform/tests/dbus_host_test.cpp',
        'platform/tests/dbus_test.cpp',
        'platform/tests/wayland_test.cpp',
        'platform/tests/dbus_variant_test.cpp',
        'platform/tests/fake_object_test.cpp',
        'platform/tests/fake_server_test.cpp',
        'platform/tests/line_server_test.cpp',
        'platform/tests/notifier_test.cpp',
        'platform/tests/pulse_test.cpp',
        include_directories: [lunebar_inc, include_directories('platform/tests')],
        dependencies: [platform_dep, fakes_dep, catch2_dep],
        cpp_args: lunebar_cpp_args,
    )
    # GLib is not TSan-instrumented: tools/tsan.supp drops the races only it can cause.
    test(
        'platform_tests',
        platform_test_exe,
        env: {
            'TSAN_OPTIONS': 'suppressions=' + meson.current_source_dir() / 'tools/tsan.supp',
            'LSAN_OPTIONS': 'suppressions=' + meson.current_source_dir() / 'tools/lsan.supp',
        },
    )

    python3 = find_program('python3')

    # Layer checks are allowlists (tools/layer_check.py): `core` includes standard headers and its
    # own only; `contract` adds `core` and its own, so a new library cannot slip in unnoticed.
    layer_check = files('tools/layer_check.py')
    test('layer_check_tests', python3, args: ['-I', files('tools/layer_check_test.py')])
    test(
        'core_purity_layer_check',
        python3,
        args: [
            '-I',
            layer_check,
            '--allow', 'lunebar/core/',
            meson.current_source_dir() / 'include/lunebar/core',
            meson.current_source_dir() / 'core/src',
        ],
    )
    test(
        'contract_std_only_layer_check',
        python3,
        args: [
            '-I',
            layer_check,
            '--allow', 'lunebar/core/',
            '--allow', 'lunebar/contract/',
            meson.current_source_dir() / 'include/lunebar/contract',
            meson.current_source_dir() / 'contract/src',
        ],
    )
    # `platform` adds GLib/GIO/glibmm/giomm/sigc++ to the std-only allowlist; nothing else
    # (no GTK, QuickJS or contract), so a higher layer's library cannot leak down into it.
    test(
        'platform_layer_check',
        python3,
        args: [
            '-I',
            layer_check,
            '--allow', 'lunebar/core/',
            '--allow', 'lunebar/platform/',
            '--allow-system', 'glib',
            '--allow-system', 'gio',
            '--allow-system', 'sigc++',
            '--allow-system', 'libsoup',
            '--allow-system', 'libsecret',
            '--allow-system', 'pulse/',
            # TSan's annotations for a handoff through GLib, which TSan can't see into.
            '--allow-system', 'sanitizer/',
            # Protocols GTK doesn't bind, on GDK's Wayland connection.
            '--allow-system', 'wayland-client',
            # D-Bus values cross as JSON.
            '--allow-system', 'nlohmann/',
            # POSIX: a secret file is checked on the descriptor it is read from.
            '--allow-system', 'fcntl.h',
            '--allow-system', 'sys/stat.h',
            '--allow-system', 'unistd.h',
            # The PNG encoder deflates and checksums with zlib.
            '--allow-system', 'zlib.h',
            meson.current_source_dir() / 'include/lunebar/platform',
            meson.current_source_dir() / 'platform/src',
        ],
    )
    # `fakes` are what `lunebar --test` and the tests share: `core` and `platform`, GLib/GIO.
    test(
        'fakes_layer_check',
        python3,
        args: [
            '-I',
            layer_check,
            '--allow', 'lunebar/core/',
            '--allow', 'lunebar/platform/',
            '--allow', 'lunebar/fakes/',
            '--allow-system', 'glib',
            '--allow-system', 'gio',
            '--allow-system', 'libsoup',
            meson.current_source_dir() / 'include/lunebar/fakes',
            meson.current_source_dir() / 'fakes/src',
        ],
    )
    # `engine` is the one layer that includes QuickJS; it sees `core` and `contract` and nothing
    # else (a header of its own folder is fine).
    test(
        'engine_layer_check',
        python3,
        args: [
            '-I',
            layer_check,
            '--allow', 'lunebar/core/',
            '--allow', 'lunebar/contract/',
            '--allow', 'lunebar/engine/',
            '--allow-system', 'quickjs',
            meson.current_source_dir() / 'include/lunebar/engine',
            meson.current_source_dir() / 'engine/src',
        ],
    )
    # `pick` is jq over text: `core` and libjq, nothing else.
    test(
        'pick_layer_check',
        python3,
        args: [
            '-I',
            layer_check,
            '--allow', 'lunebar/core/',
            '--allow', 'lunebar/pick/',
            '--allow-system', 'jq',
            meson.current_source_dir() / 'include/lunebar/pick',
            meson.current_source_dir() / 'pick/src',
        ],
    )
    # `ui` is GTK on top of the protocol's values: `core`, `contract` and GLib/GTK through their
    # C++ bindings (glibmm, giomm, gtkmm, gdkmm, pangomm, sigc++), nothing else.
    test(
        'ui_layer_check',
        python3,
        args: [
            '-I',
            layer_check,
            '--allow', 'lunebar/core/',
            '--allow', 'lunebar/contract/',
            '--allow', 'lunebar/ui/',
            '--allow-system', 'glib',
            '--allow-system', 'gio',
            '--allow-system', 'gtk',
            '--allow-system', 'gdk',
            '--allow-system', 'pango',
            '--allow-system', 'sigc++',
            '--allow-system', 'wayland-client',
            meson.current_source_dir() / 'include/lunebar/ui',
            meson.current_source_dir() / 'ui/src',
        ],
    )
    # `bridge` is the host's side of the protocol: `core`, `contract`, `platform` (the D-Bus
    # handles) and `ui` (so GTK, which `ui` brings), and no engine or QuickJS (a header of its own
    # folder is fine).
    test(
        'bridge_layer_check',
        python3,
        args: [
            '-I',
            layer_check,
            '--allow', 'lunebar/core/',
            '--allow', 'lunebar/contract/',
            '--allow', 'lunebar/bridge/',
            '--allow', 'lunebar/pick/',
            '--allow', 'lunebar/platform/',
            '--allow', 'lunebar/services/',
            '--allow', 'lunebar/ui/',
            '--allow-system', 'glib',
            '--allow-system', 'gio',
            '--allow-system', 'gtk',
            '--allow-system', 'gdk',
            '--allow-system', 'nlohmann/',
            meson.current_source_dir() / 'include/lunebar/bridge',
            meson.current_source_dir() / 'bridge/src',
        ],
    )
    # `services` is what the built-in services share, over `core` and `contract`; one that talks to
    # D-Bus or Wayland uses `platform` too, and so GLib's types in its own interfaces.
    test(
        'services_layer_check',
        python3,
        args: [
            '-I',
            layer_check,
            '--allow', 'lunebar/core/',
            '--allow', 'lunebar/contract/',
            '--allow', 'lunebar/platform/',
            '--allow', 'lunebar/services/',
            '--allow-system', 'glibmm',
            '--allow-system', 'giomm',
            # What `system` reads: the mounts' sizes and the machine's tick and page.
            '--allow-system', 'sys/statvfs.h',
            '--allow-system', 'unistd.h',
            # A compositor's IPC speaks JSON.
            '--allow-system', 'nlohmann/',
            # The generic compositor backend speaks the protocols `platform` generates the C
            # bindings of.
            '--allow', 'ext-workspace-v1-client-protocol.h',
            '--allow', 'wlr-foreign-toplevel-management-unstable-v1-client-protocol.h',
            meson.current_source_dir() / 'include/lunebar/services',
            meson.current_source_dir() / 'services/src',
        ],
    )
    # `app` runs the bar over `bridge` and `ui`: their layers and what they bring, no engine.
    test(
        'app_layer_check',
        python3,
        args: [
            '-I',
            layer_check,
            '--allow', 'lunebar/core/',
            '--allow', 'lunebar/contract/',
            '--allow', 'lunebar/bridge/',
            '--allow', 'lunebar/ui/',
            '--allow', 'lunebar/app/',
            '--allow-system', 'glib',
            '--allow-system', 'gio',
            '--allow-system', 'gtk',
            '--allow-system', 'gdk',
            '--allow-system', 'nlohmann/',
            '--allow-system', 'sys/',
            '--allow-system', 'unistd.h',
            '--allow-system', 'fcntl.h',
            '--allow-system', 'poll.h',
            meson.current_source_dir() / 'include/lunebar/app',
            meson.current_source_dir() / 'app/src',
        ],
    )
    # `builtins` is generated tables over `contract`; its build tool (`builtins/tools`) is the one
    # place outside `engine` that runs the engine, at build time.
    test(
        'builtins_layer_check',
        python3,
        args: [
            '-I',
            layer_check,
            '--allow', 'lunebar/core/',
            '--allow', 'lunebar/contract/',
            '--allow', 'lunebar/builtins/',
            meson.current_source_dir() / 'include/lunebar/builtins',
        ],
    )
endif
