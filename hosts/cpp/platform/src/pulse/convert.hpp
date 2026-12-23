#pragma once

#include "lunebar/platform/pulse/types.hpp"

#include <pulse/introspect.h>
#include <pulse/proplist.h>
#include <pulse/volume.h>

namespace lunebar::platform::pulse {

/// libpulse's records as plain values.
[[nodiscard]] Device device_of(const pa_sink_info& info);
[[nodiscard]] Device device_of(const pa_source_info& info);
[[nodiscard]] Stream stream_of(const pa_sink_input_info& info);
[[nodiscard]] Stream stream_of(const pa_source_output_info& info);
[[nodiscard]] Server server_of(const pa_server_info& info);

/// `volume` as libpulse's, for a change. Not valid for no channels or more than `kMaxChannels`.
[[nodiscard]] pa_cvolume cvolume_of(const Volumes& volume);

} // namespace lunebar::platform::pulse
