# The composition root: the one place that builds the real platform (`platform`, the QuickJS
# `engine`, the embedded `builtins`) and hands it to the layers above, which only see `core`'s
# interfaces. No layer check: it is allowed to reach every layer.
main_sources = files(
    'src/audio_fake.cpp',
    'src/bar.cpp',
    'src/battery_fake.cpp',
    'src/brightness_fake.cpp',
    'src/bluetooth_fake.cpp',
    'src/compositor_fake.cpp',
    'src/environment.cpp',
    'src/fake_bus.cpp',
    'src/fake_http.cpp',
    'src/location_fake.cpp',
    'src/main.cpp',
    'src/media_fake.cpp',
    'src/module.cpp',
    'src/msg.cpp',
    'src/network_fake.cpp',
    'src/power_fake.cpp',
    'src/init.cpp',
    'src/secret.cpp',
    'src/sensors_fake.cpp',
    'src/service_fakes.cpp',
    'src/socket_server.cpp',
    'src/system_fake.cpp',
    'src/test_host.cpp',
    'src/tray_fake.cpp',
)

lunebar_exe = executable(
    'lunebar',
    main_sources,
    include_directories: lunebar_inc,
    dependencies: [
        app_dep,
        builtins_dep,
        cli11_dep,
        engine_dep,
        fakes_dep,
        platform_dep,
        services_dep,
    ],
    cpp_args: lunebar_cpp_args + ['-DLUNEBAR_VERSION="@0@"'.format(meson.project_version())],
    install: true,
)
