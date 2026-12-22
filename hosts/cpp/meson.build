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
    # Enable libstdc++ assertions (GCC, and Clang on Linux using libstdc++) and libc++ extensive
    # hardening when building against libc++.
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

use_pch = get_option('pch')
lunebar_inc = include_directories('include')

# Third-party subproject defaults: keep strict -Werror on Lunebar code only.
wrap_opts = ['werror=false', 'warning_level=0']

glibmm_dep = dependency('glibmm-2.68', include_type: 'system')
giomm_dep = dependency('giomm-2.68', include_type: 'system')
sigc_dep = dependency('sigc++-3.0', include_type: 'system')
gtkmm_dep = dependency('gtkmm-4.0', include_type: 'system')
layer_shell_dep = dependency('gtk4-layer-shell-0', include_type: 'system')

spdlog_dep = dependency('spdlog', include_type: 'system', default_options: wrap_opts + ['tests=disabled'])
nlohmann_json_dep = dependency('nlohmann_json', include_type: 'system', default_options: wrap_opts)
cli11_dep = dependency('CLI11', include_type: 'system', default_options: wrap_opts)
quickjs_ng_dep = dependency('quickjs-ng', include_type: 'system', default_options: wrap_opts)

# Strict layer DAG: core -> platform -> ui -> bridge -> app
subdir('core')
subdir('platform')
subdir('ui')
subdir('bridge')
subdir('testing')
subdir('app')

if get_option('tests')
    catch2_dep = dependency(
        'catch2-with-main',
        include_type: 'system',
        default_options: wrap_opts + ['tests=false'],
    )

    core_test_exe = executable(
        'core_test',
        'core/tests/core_test.cpp',
        include_directories: lunebar_inc,
        dependencies: [core_dep, testing_dep, catch2_dep],
        cpp_args: lunebar_cpp_args,
    )
    test('core_tests', core_test_exe)

    platform_test_exe = executable(
        'platform_test',
        'platform/tests/platform_test.cpp',
        include_directories: lunebar_inc,
        dependencies: [platform_dep, testing_dep, catch2_dep],
        cpp_args: lunebar_cpp_args,
    )
    test('platform_tests', platform_test_exe)

    bridge_test_exe = executable(
        'bridge_test',
        'bridge/tests/bridge_test.cpp',
        include_directories: lunebar_inc,
        dependencies: [bridge_dep, testing_dep, quickjs_ng_dep, catch2_dep],
        cpp_args: lunebar_cpp_args,
    )
    test('bridge_tests', bridge_test_exe)

    # Layer-boundary check: `core` must remain strictly std-only.
    python3 = find_program('python3')
    test(
        'core_std_only_layer_check',
        python3,
        args: [
            '-c',
            'import pathlib, re, sys; '
            + 'pat = re.compile(r"#\\s*include\\s*[<\"](glib|gtk|gio|sigc|quickjs|spdlog|nlohmann|CLI)"); '
            + 'roots = [pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])]; '
            + 'bad = [f"{p}:{i+1}: {l.strip()}" for r in roots for p in r.rglob("*") '
            + 'if p.suffix in (".hpp", ".cpp") for i, l in enumerate(p.read_text().splitlines()) if pat.search(l)]; '
            + 'print("\\n".join(bad), file=sys.stderr) if bad else None; '
            + 'sys.exit(1 if bad else 0)',
            meson.current_source_dir() / 'include/lunebar/core',
            meson.current_source_dir() / 'core/src',
        ],
    )
endif
