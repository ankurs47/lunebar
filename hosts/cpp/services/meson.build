services_sources = files(
    'src/arguments.cpp',
    'src/battery/convert.cpp',
    'src/battery/service.cpp',
    'src/battery/upower.cpp',
    'src/audio/convert.cpp',
    'src/audio/pulse.cpp',
    'src/audio/pulse_fetch.cpp',
    'src/audio/pulse_requests.cpp',
    'src/audio/service.cpp',
    'src/audio/snapshot.cpp',
    'src/audio/tables.cpp',
    'src/audio/values.cpp',
    'src/audio/writes.cpp',
    'src/brightness/backlight.cpp',
    'src/brightness/ddc.cpp',
    'src/brightness/displays.cpp',
    'src/brightness/service.cpp',
    'src/brightness/snapshot.cpp',
    'src/caps.cpp',
    'src/feeds.cpp',
    'src/network/service.cpp',
    'src/network/snapshot.cpp',
    'src/network/values.cpp',
    'src/options.cpp',
    'src/power/daemons.cpp',
    'src/power/logind.cpp',
    'src/power/profiles.cpp',
    'src/power/service.cpp',
    'src/power/snapshot.cpp',
    'src/published.cpp',
    'src/registry.cpp',
    'src/sensors/chips.cpp',
    'src/sensors/hwmon.cpp',
    'src/sensors/service.cpp',
    'src/service.cpp',
    'src/setter.cpp',
    'src/system/disks.cpp',
    'src/system/monitor.cpp',
    'src/system/proc.cpp',
    'src/system/processes.cpp',
    'src/system/reading.cpp',
    'src/system/service.cpp',
)

# `services` is what the built-in services share: the values each publishes to the runtimes
# subscribed to it, its feeds, the registry that makes one on first access, and the capability set.
# The services themselves sit on it (those that read files and sockets, like `system`, need only
# `core`; those that talk to D-Bus or Wayland use `platform` too).
services_lib = static_library(
    'lunebar_services',
    services_sources,
    include_directories: lunebar_inc,
    dependencies: [core_dep, contract_dep, platform_dep],
    cpp_args: lunebar_cpp_args,
)

services_dep = declare_dependency(
    include_directories: lunebar_inc,
    link_with: services_lib,
    dependencies: [core_dep, contract_dep, platform_dep],
)
