#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace lunebar::platform {

/// An 8-bit RGBA PNG of the image `argb`, `width` by `height` pixels of A, R, G, B bytes each
/// (SNI's pixmaps: unpremultiplied ARGB32, big-endian). Empty if the size doesn't fit the pixels.
[[nodiscard]] std::string encode_png(std::uint32_t width, std::uint32_t height,
                                     std::span<const std::uint8_t> argb);

} // namespace lunebar::platform
