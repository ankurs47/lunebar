#include "lunebar/platform/png.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cstring>
#include <string>
#include <vector>
#include <zlib.h>

using lunebar::platform::encode_png;

namespace {

std::uint32_t u32_at(const std::string& bytes, std::size_t at) {
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        value = (value << 8U) | static_cast<std::uint8_t>(bytes[at + i]);
    }
    return value;
}

struct Chunk {
    std::string type;
    std::string data;
    bool crc_ok = false;
};

std::vector<Chunk> chunks_of(const std::string& png) {
    std::vector<Chunk> chunks;
    for (std::size_t at = 8; at < png.size();) {
        const auto length = u32_at(png, at);
        Chunk chunk;
        chunk.type = png.substr(at + 4, 4);
        chunk.data = png.substr(at + 8, length);
        const auto* const covered = reinterpret_cast<const Bytef*>(png.data() + at + 4); // NOLINT
        chunk.crc_ok = u32_at(png, at + 8 + length) ==
                       static_cast<std::uint32_t>(
                           crc32(crc32(0, Z_NULL, 0), covered, static_cast<uInt>(4 + length)));
        chunks.push_back(std::move(chunk));
        at += 12 + length;
    }
    return chunks;
}

} // namespace

TEST_CASE("a pixmap becomes an RGBA PNG whose pixels are the same", "[png]") {
    // Two pixels: opaque red, and half-transparent blue, as A, R, G, B.
    const std::vector<std::uint8_t> argb = {0xFF, 0xFF, 0x00, 0x00, 0x80, 0x00, 0x00, 0xFF};
    const auto png = encode_png(2, 1, argb);
    REQUIRE(png.size() > 8);
    CHECK(png.substr(1, 3) == "PNG");
    const auto chunks = chunks_of(png);
    REQUIRE(chunks.size() == 3);
    CHECK(chunks[0].type == "IHDR");
    CHECK(chunks[1].type == "IDAT");
    CHECK(chunks[2].type == "IEND");
    for (const auto& chunk : chunks) {
        CHECK(chunk.crc_ok);
    }
    CHECK(u32_at(chunks[0].data, 0) == 2);
    CHECK(u32_at(chunks[0].data, 4) == 1);
    CHECK(chunks[0].data[8] == 8);
    CHECK(chunks[0].data[9] == 6);

    std::string raw(32, '\0');
    auto size = static_cast<uLongf>(raw.size());
    REQUIRE(uncompress(reinterpret_cast<Bytef*>(raw.data()), &size,           // NOLINT
                       reinterpret_cast<const Bytef*>(chunks[1].data.data()), // NOLINT
                       static_cast<uLong>(chunks[1].data.size())) == Z_OK);
    raw.resize(size);
    // The filter type, then R, G, B, A of each pixel.
    CHECK(raw == std::string("\0\xFF\x00\x00\xFF\x00\x00\xFF\x80", 9));
}

TEST_CASE("a size that doesn't fit the pixels, or no size, is no PNG", "[png]") {
    CHECK(encode_png(2, 2, std::vector<std::uint8_t>(15)).empty());
    CHECK(encode_png(0, 1, {}).empty());
    CHECK(encode_png(1, 0, {}).empty());
    // 2^31 by 2^31 pixels is 2^64 bytes of RGBA, which wraps to none.
    CHECK(encode_png(0x80000000U, 0x80000000U, {}).empty());
    CHECK(encode_png(0xFFFFFFFFU, 0xFFFFFFFFU, std::vector<std::uint8_t>(4)).empty());
    CHECK(encode_png(0x40000000U, 0x40000000U, {}).empty());
}

TEST_CASE("the same pixels make the same bytes", "[png]") {
    const std::vector<std::uint8_t> argb(std::size_t{4} * 4 * 4, 0x7F);
    CHECK(encode_png(4, 4, argb) == encode_png(4, 4, argb));
}
