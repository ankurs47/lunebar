#include "lunebar/platform/png.hpp"

#include <array>
#include <zlib.h>

namespace lunebar::platform {

namespace {

constexpr std::array<char, 8> kSignature = {'\x89', 'P', 'N', 'G', '\r', '\n', '\x1a', '\n'};
constexpr std::size_t kChannels = 4;
constexpr std::uint32_t kMaxSide = 0x7FFFFFFF;

void put_u32(std::string& out, std::uint32_t value) {
    for (const auto shift : {24U, 16U, 8U, 0U}) {
        out.push_back(static_cast<char>((value >> shift) & 0xFFU));
    }
}

// One chunk: its length, type, data and the CRC of type and data.
void put_chunk(std::string& out, std::string_view type, std::string_view data) {
    put_u32(out, static_cast<std::uint32_t>(data.size()));
    const auto start = out.size();
    out.append(type);
    out.append(data);
    const auto* const bytes = reinterpret_cast<const Bytef*>(out.data() + start); // NOLINT
    put_u32(out, static_cast<std::uint32_t>(
                     crc32(crc32(0, Z_NULL, 0), bytes, static_cast<uInt>(out.size() - start))));
}

// The scanlines, each led by filter type 0 (none), as RGBA.
std::string scanlines(std::uint32_t width, std::uint32_t height,
                      std::span<const std::uint8_t> argb) {
    const std::size_t row = static_cast<std::size_t>(width) * kChannels;
    std::string raw;
    raw.reserve((row + 1) * height);
    for (std::uint32_t y = 0; y < height; ++y) {
        raw.push_back('\0');
        for (std::size_t x = 0; x < row; x += kChannels) {
            const auto pixel = argb.subspan((y * row) + x, kChannels);
            for (const auto at : {1U, 2U, 3U, 0U}) {
                raw.push_back(static_cast<char>(pixel[at]));
            }
        }
    }
    return raw;
}

} // namespace

std::string encode_png(std::uint32_t width, std::uint32_t height,
                       std::span<const std::uint8_t> argb) {
    // The sides are bounded as PNG bounds them, so the product of both fits 64 bits; the pixels'
    // size is compared by division, which can't wrap.
    const std::uint64_t pixels = std::uint64_t{width} * height;
    if (width == 0 || height == 0 || width > kMaxSide || height > kMaxSide ||
        argb.size() % kChannels != 0 || argb.size() / kChannels != pixels) {
        return {};
    }
    const auto raw = scanlines(width, height, argb);
    std::string packed(compressBound(static_cast<uLong>(raw.size())), '\0');
    auto size = static_cast<uLongf>(packed.size());
    if (compress2(reinterpret_cast<Bytef*>(packed.data()), &size, // NOLINT
                  reinterpret_cast<const Bytef*>(raw.data()),     // NOLINT
                  static_cast<uLong>(raw.size()), Z_DEFAULT_COMPRESSION) != Z_OK) {
        return {};
    }
    packed.resize(size);
    std::string header;
    put_u32(header, width);
    put_u32(header, height);
    // 8 bits, RGBA, deflate, no filter beyond per-row type 0, no interlace.
    header.append({'\x08', '\x06', '\0', '\0', '\0'});
    std::string png(kSignature.data(), kSignature.size());
    put_chunk(png, "IHDR", header);
    put_chunk(png, "IDAT", packed);
    put_chunk(png, "IEND", "");
    return png;
}

} // namespace lunebar::platform
