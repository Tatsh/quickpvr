#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <fmt/format.h>
#include <fmt/ranges.h>

#include "pvr/pvr.h"

namespace {

using Bytes = std::vector<std::uint8_t>;

struct TestCase {
    std::string_view name;
    std::function<void()> body;
};

std::vector<TestCase> &registry() {
    static std::vector<TestCase> tests;
    return tests;
}

struct Registration {
    Registration(std::string_view name, std::function<void()> body) {
        registry().push_back({name, std::move(body)});
    }
};

// Set by a failing check; the check then returns from the test.
std::string currentFailure;

bool recordFailure(const char *file, int line, const std::string &message) {
    currentFailure = fmt::format("{}:{}: {}", file, line, message);
    return false;
}

std::string describe(const Pvr::Color &color) {
    return fmt::format("({})", fmt::join(color, ","));
}

Pvr::Color pixelAt(const Pvr::Image &image, std::uint32_t x, std::uint32_t y) {
    const auto *p = image.rgba.data() + (static_cast<std::size_t>(y) * image.width + x) * 4;
    return {p[0], p[1], p[2], p[3]};
}

#define TEST(name)                                                                                 \
    void name();                                                                                   \
    const Registration register##name(#name, name);                                                \
    void name()

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            recordFailure(__FILE__, __LINE__, "CHECK(" #condition ") failed");                     \
            return;                                                                                \
        }                                                                                          \
    } while (0)

#define CHECK_EQ(actual, expected)                                                                 \
    do {                                                                                           \
        const auto actualValue = (actual);                                                         \
        const auto expectedValue = (expected);                                                     \
        if (!(actualValue == expectedValue)) {                                                     \
            recordFailure(__FILE__,                                                                \
                          __LINE__,                                                                \
                          fmt::format("{} == {} failed: {} != {}",                                 \
                                      #actual,                                                     \
                                      #expected,                                                   \
                                      +actualValue,                                                \
                                      +expectedValue));                                            \
            return;                                                                                \
        }                                                                                          \
    } while (0)

#define CHECK_PIXEL(image, x, y, ...)                                                              \
    do {                                                                                           \
        const Pvr::Color expectedColor = __VA_ARGS__;                                              \
        const auto actualColor = pixelAt(image, x, y);                                             \
        if (actualColor != expectedColor) {                                                        \
            recordFailure(__FILE__,                                                                \
                          __LINE__,                                                                \
                          fmt::format("pixel ({},{}) is {}, expected {}",                          \
                                      x,                                                           \
                                      y,                                                           \
                                      describe(actualColor),                                       \
                                      describe(expectedColor)));                                   \
            return;                                                                                \
        }                                                                                          \
    } while (0)

// Unwraps a std::expected, failing the test with the error message when it has an error.
#define REQUIRE_VALUE(variable, expression)                                                        \
    auto variable = (expression);                                                                  \
    if (!variable) {                                                                               \
        recordFailure(__FILE__,                                                                    \
                      __LINE__,                                                                    \
                      fmt::format("{} failed: {}", #expression, variable.error().message));        \
        return;                                                                                    \
    }

void appendU16(Bytes &out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value));
    out.push_back(static_cast<std::uint8_t>(value >> 8));
}

void appendU32(Bytes &out, std::uint32_t value) {
    appendU16(out, value & 0xFFFF);
    appendU16(out, value >> 16);
}

void appendU64(Bytes &out, std::uint64_t value) {
    appendU32(out, static_cast<std::uint32_t>(value));
    appendU32(out, static_cast<std::uint32_t>(value >> 32));
}

void appendText(Bytes &out, std::string_view text) {
    out.insert(out.end(), text.begin(), text.end());
}

Bytes readSample(std::string_view name) {
    std::ifstream file(fmt::format("{}/{}", PVR_SAMPLES_DIR, name), std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(file), {});
}

// A PowerVR version 2 header as PVRTexTool writes it.
Bytes legacyHeader(std::uint32_t width,
                   std::uint32_t height,
                   std::uint32_t flags,
                   std::uint32_t dataSize,
                   std::uint32_t bitCount,
                   std::initializer_list<std::uint32_t> masks) {
    constexpr std::uint32_t kHeaderSize = 52;
    constexpr std::uint32_t kTag = 0x21525650;
    Bytes out;
    for (const auto value : {kHeaderSize, height, width, 0U, flags, dataSize, bitCount}) {
        appendU32(out, value);
    }
    for (const auto mask : masks) {
        appendU32(out, mask);
    }
    appendU32(out, kTag);
    appendU32(out, 1);
    return out;
}

Bytes pvrtChunk(std::uint8_t pixelFormat,
                std::uint8_t dataFormat,
                std::uint16_t width,
                std::uint16_t height,
                const Bytes &body) {
    Bytes out;
    appendText(out, "PVRT");
    appendU32(out, static_cast<std::uint32_t>(8 + body.size()));
    out.push_back(pixelFormat);
    out.push_back(dataFormat);
    appendU16(out, 0);
    appendU16(out, width);
    appendU16(out, height);
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

// Twiddled offset of (x, y) in a square texture, with y in the even bits and x in the odd bits.
std::size_t morton(std::uint32_t x, std::uint32_t y) {
    std::size_t index = 0;
    for (unsigned bit = 0; bit < 16; ++bit) {
        index |= static_cast<std::size_t>((y >> bit) & 1) << (2 * bit);
        index |= static_cast<std::size_t>((x >> bit) & 1) << (2 * bit + 1);
    }
    return index;
}

Bytes version3Header(std::uint64_t pixelFormat,
                     std::uint32_t width,
                     std::uint32_t height,
                     const Bytes &metadata = {}) {
    Bytes out;
    appendText(out, std::string_view("PVR\x03", 4));
    appendU32(out, 0);
    appendU64(out, pixelFormat);
    appendU32(out, 0);
    appendU32(out, 0);
    appendU32(out, height);
    appendU32(out, width);
    for (const auto value : {1U, 1U, 1U, 1U}) {
        appendU32(out, value);
    }
    appendU32(out, static_cast<std::uint32_t>(metadata.size()));
    out.insert(out.end(), metadata.begin(), metadata.end());
    return out;
}

// PVR v3 compressed format identifiers and channel types.
constexpr std::uint64_t kPvrtc2FourBit = 5;
constexpr std::uint64_t kEtc1 = 6;
constexpr std::uint64_t kBc6h = 14;
constexpr std::uint64_t kBc7 = 15;
constexpr std::uint64_t kEtc2Rgb = 22;
constexpr std::uint64_t kEtc2Rgba = 23;
constexpr std::uint64_t kEtc2RgbA1 = 24;
constexpr std::uint64_t kEacR11 = 25;
constexpr std::uint64_t kEacRg11 = 26;
constexpr std::uint64_t kAstc4x4 = 27;
constexpr std::uint64_t kAstc12x12 = 40;
constexpr std::uint32_t kSignedByteNormalized = 1;
constexpr std::uint32_t kSignedFloat = 12;

Bytes withChannelType(Bytes header, std::uint32_t channelType) {
    constexpr std::size_t kChannelTypeOffset = 20;
    for (std::size_t i = 0; i < 4; ++i) {
        header[kChannelTypeOffset + i] = static_cast<std::uint8_t>(channelType >> (8 * i));
    }
    return header;
}

// Set @p count bits of @p block from bit @p position up, least significant bit first.
void setBits(Bytes &block, unsigned position, unsigned count, std::uint32_t value) {
    for (unsigned i = 0; i < count; ++i, ++position) {
        const auto mask = static_cast<std::uint8_t>(1U << (position % 8));
        if (((value >> i) & 1) != 0) {
            block[position / 8] |= mask;
        } else {
            block[position / 8] &= static_cast<std::uint8_t>(~mask);
        }
    }
}

std::uint64_t version3Format(std::string_view channels, std::initializer_list<unsigned> bits) {
    std::uint64_t format = 0;
    for (std::size_t i = 0; i < channels.size(); ++i) {
        format |= static_cast<std::uint64_t>(static_cast<unsigned char>(channels[i])) << (8 * i);
    }
    unsigned i = 0;
    for (const auto count : bits) {
        format |= static_cast<std::uint64_t>(count) << (32 + 8 * i);
        ++i;
    }
    return format;
}

double meanDifference(const Pvr::Image &image, const Pvr::Image &reference, bool flipped) {
    const auto row = static_cast<std::size_t>(image.width) * 4;
    double total = 0;
    for (std::size_t i = 0; i < image.rgba.size(); i += 4) {
        const auto y = i / row;
        const auto j = flipped ? (image.height - 1 - y) * row + i % row : i;
        for (std::size_t c = 0; c < 3; ++c) {
            total += std::abs(int{image.rgba[i + c]} - int{reference.rgba[j + c]});
        }
    }
    return total / (image.width * image.height * 3.0);
}

// PowerVR legacy.

TEST(legacyDdrBannerRgba4444) {
    // A DDR S+ banner in RGBA4444 with the alpha flag and masks, filled with 0xD4FF.
    auto data = legacyHeader(4, 2, 0x8010, 16, 16, {0xF000, 0x0F00, 0x00F0, 0x000F});
    for (int i = 0; i < 8; ++i) {
        appendU16(data, 0xD4FF);
    }
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK(result->container == Pvr::Container::Legacy);
    CHECK_EQ(result->images.size(), std::size_t{1});
    const auto &image = result->images[0];
    CHECK_EQ(image.width, 4U);
    CHECK_EQ(image.height, 2U);
    CHECK(image.format == "RGBA4444");
    CHECK_PIXEL(image, 3, 1, {0xDD, 0x44, 0xFF, 0xFF});
}

TEST(legacyUnknownTypeUsesMasks) {
    // Pixel type 0x30 is not in the table. The header masks (BGR565) describe the data.
    auto data = legacyHeader(1, 1, 0x30, 2, 16, {0x001F, 0x07E0, 0xF800, 0});
    appendU16(data, 0x001F);
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK_PIXEL(result->images[0], 0, 0, {0xFF, 0, 0, 0xFF});
}

TEST(legacyVerticalFlipFlag) {
    auto data = legacyHeader(1, 2, 0x10000 | 0x12, 8, 32, {0, 0, 0, 0});
    for (const std::uint8_t value : {1, 2, 3, 4, 5, 6, 7, 8}) {
        data.push_back(value);
    }
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK_PIXEL(result->images[0], 0, 0, {5, 6, 7, 8});
    CHECK_PIXEL(result->images[0], 0, 1, {1, 2, 3, 4});
}

TEST(legacyTwiddled) {
    // 2x2 RGBA8888 twiddled, stored as (0, 0), (0, 1), (1, 0), then (1, 1).
    auto data = legacyHeader(2, 2, 0x200 | 0x12, 16, 32, {0, 0, 0, 0});
    for (const std::uint8_t value : {0, 1, 2, 3}) {
        data.insert(data.end(), 4, value);
    }
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK_PIXEL(result->images[0], 0, 1, {1, 1, 1, 1});
    CHECK_PIXEL(result->images[0], 1, 0, {2, 2, 2, 2});
}

TEST(legacyDxt1) {
    // One BC1 block in which colour 0 is red, colour 1 is blue, and every index selects colour 1.
    auto data = legacyHeader(4, 4, 0x20, 8, 4, {0, 0, 0, 0});
    appendU16(data, 0xF800);
    appendU16(data, 0x001F);
    appendU32(data, 0x55555555);
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK(result->images[0].format == "DXT1");
    CHECK_PIXEL(result->images[0], 2, 2, {0, 0, 0xFF, 0xFF});
}

TEST(legacySamples) {
    REQUIRE_VALUE(reference, Pvr::decode(readSample("pvr2/RGBA8888.pvr")));
    const auto &referenceImage = reference->images[0];
    // The Limbic samples with headers are stored bottom-up without the flip flag, as OpenGL
    // expects, while texturetool's headerless output is top-down.
    for (const auto name : {"pvr2/RGB888.pvr",
                            "pvr2/RGB565.pvr",
                            "pvr2/RGBA4444.pvr",
                            "pvr2/RGBA5551.pvr",
                            "pvr2/pvrtc4bpp.pvr",
                            "pvr2/apple_4bpp.pvr"}) {
        REQUIRE_VALUE(result, Pvr::decode(readSample(name)));
        const auto &image = result->images[0];
        CHECK_EQ(image.width, referenceImage.width);
        CHECK_EQ(image.height, referenceImage.height);
        const bool flipped = std::strstr(name, "apple") != nullptr;
        const auto difference = meanDifference(image, referenceImage, flipped);
        if (difference > 12) {
            recordFailure(__FILE__,
                          __LINE__,
                          fmt::format("{} differs from RGBA8888 by {}", name, difference));
            return;
        }
    }
    REQUIRE_VALUE(banner, Pvr::decode(readSample("brighterday.pvr")));
    CHECK_EQ(banner->images[0].width, 256U);
    CHECK_EQ(banner->images[0].height, 64U);
}

TEST(applePvrtcDetection) {
    REQUIRE_VALUE(twoBit, Pvr::decode(readSample("pvr2/apple_2bpp.pvr")));
    CHECK(twoBit->container == Pvr::Container::ApplePvrtc);
    CHECK(twoBit->images[0].format == "PVRTC 2bpp");
    CHECK_EQ(twoBit->images[0].width, 256U);
    REQUIRE_VALUE(fourBit, Pvr::decode(readSample("pvr2/apple_4bpp.pvr")));
    CHECK(fourBit->images[0].format == "PVRTC 4bpp");
    CHECK_EQ(fourBit->images[0].width, 256U);
}

TEST(reportsBitsPerPixel) {
    const std::pair<std::string_view, std::uint32_t> samples[] = {
        {"brighterday.pvr", 16},
        {"pvr2/RGB888.pvr", 24},
        {"pvr2/RGBA8888.pvr", 32},
        {"pvr2/I8.pvr", 8},
        {"pvr2/pvrtc2bpp.pvr", 2},
        {"pvr2/apple_4bpp.pvr", 4},
        {"dreamcast/logo_argb4444_twiddled.pvr", 16},
        {"dreamcast/logo_pal8.pvr", 8},
    };
    for (const auto &[name, bits] : samples) {
        REQUIRE_VALUE(result, Pvr::decode(readSample(name)));
        CHECK_EQ(result->images[0].bitsPerPixel, bits);
    }
}

TEST(describesFiles) {
    REQUIRE_VALUE(texture, Pvr::decode(readSample("dreamcast/logo_argb4444_twiddled.pvr")));
    const auto single = Pvr::describe(*texture);
    CHECK(single.container == Pvr::Container::Dreamcast);
    CHECK_EQ(single.textureCount, std::size_t{1});
    CHECK_EQ(single.width.value_or(0), 256U);
    CHECK_EQ(single.height.value_or(0), 256U);
    CHECK_EQ(single.bitsPerPixel.value_or(0), 16U);
    CHECK(single.format == "ARGB4444, twiddled, global index 1");

    REQUIRE_VALUE(pack, Pvr::decode(readSample("dreamcast/PACK_T.PVR")));
    const auto sheet = Pvr::describe(*pack);
    CHECK(sheet.container == Pvr::Container::DreamcastPack);
    CHECK_EQ(sheet.textureCount, std::size_t{2});
    CHECK(!sheet.width && !sheet.height && !sheet.bitsPerPixel);
    CHECK(sheet.format == "256x256 texture 0: ARGB4444, twiddled; "
                          "256x64 texture 1: RGB565, twiddled rectangle");
}

// PowerVR version 3.

TEST(version3Rgba8888) {
    auto data = version3Header(version3Format("rgba", {8, 8, 8, 8}), 2, 1);
    for (const std::uint8_t value : {10, 20, 30, 40, 50, 60, 70, 80}) {
        data.push_back(value);
    }
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK(result->container == Pvr::Container::Version3);
    CHECK(result->images[0].format == "RGBA8888");
    CHECK_PIXEL(result->images[0], 1, 0, {50, 60, 70, 80});
}

TEST(version3PackedRgb565) {
    // Packed formats put the first channel in the most significant bits.
    auto data = version3Header(version3Format("rgb", {5, 6, 5}), 1, 1);
    appendU16(data, 0x07E0);
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK_PIXEL(result->images[0], 0, 0, {0, 0xFF, 0, 0xFF});
}

TEST(version3LuminanceAlpha) {
    auto data = version3Header(version3Format("la", {8, 8}), 1, 1);
    data.push_back(0x80);
    data.push_back(0x40);
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK_PIXEL(result->images[0], 0, 0, {0x80, 0x80, 0x80, 0x40});
}

TEST(version3OrientationMetadata) {
    Bytes metadata;
    appendU32(metadata, 0x03525650);
    appendU32(metadata, 3);
    appendU32(metadata, 3);
    // A Y orientation of 1 means the rows run bottom-up.
    metadata.insert(metadata.end(), {0, 1, 0});
    auto data = version3Header(version3Format("rgba", {8, 8, 8, 8}), 1, 2, metadata);
    for (const std::uint8_t value : {1, 1, 1, 1, 2, 2, 2, 2}) {
        data.push_back(value);
    }
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK_PIXEL(result->images[0], 0, 0, {2, 2, 2, 2});
}

TEST(version3Bc3) {
    constexpr std::uint64_t kBc3 = 11;
    auto data = version3Header(kBc3, 4, 4);
    // Alpha endpoints 255 and 0 with every index 1 (alpha 0); the colour block is green.
    data.insert(data.end(), {0xFF, 0x00, 0x49, 0x92, 0x24, 0x49, 0x92, 0x24});
    appendU16(data, 0x07E0);
    appendU16(data, 0x0000);
    appendU32(data, 0);
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK_PIXEL(result->images[0], 1, 1, {0, 0xFF, 0, 0});
}

TEST(version3UnsupportedFormat) {
    constexpr std::uint64_t kOneBitPerPixel = 18;
    auto data = version3Header(kOneBitPerPixel, 8, 8);
    data.resize(data.size() + 8);
    const auto result = Pvr::decode(data);
    CHECK(!result);
    CHECK(result.error().code == Pvr::ErrorCode::Unsupported);
    CHECK(result.error().message.find("1bpp") != std::string::npos);
}

// ETC1, ETC2, and EAC.

TEST(version3Etc1Individual) {
    // Individual mode: subblock 0 (x < 2) is red and subblock 1 is green. Every index selects the
    // small positive modifier of table 0, +2.
    auto data = version3Header(kEtc1, 4, 4);
    data.insert(data.end(), {0xF0, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK(result->images[0].format == "ETC1");
    CHECK_EQ(result->images[0].bitsPerPixel, 4U);
    CHECK_PIXEL(result->images[0], 0, 0, {255, 2, 2, 255});
    CHECK_PIXEL(result->images[0], 2, 3, {2, 255, 2, 255});
}

TEST(legacyEtc1) {
    auto data = legacyHeader(4, 4, 0x36, 8, 4, {0, 0, 0, 0});
    data.insert(data.end(), {0xF0, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK(result->images[0].format == "ETC1");
    CHECK_PIXEL(result->images[0], 1, 1, {255, 2, 2, 255});
    CHECK_PIXEL(result->images[0], 3, 1, {2, 255, 2, 255});
}

TEST(version3Etc2Modes) {
    // One block each of the T, H, and planar modes. The expected texels match texture2ddecoder.
    struct Sample {
        Bytes block;
        std::uint32_t x;
        std::uint32_t y;
        Pvr::Color color;
    };
    const Sample samples[] = {
        {{0xF9, 0x38, 0x0B, 0x8E, 0xDB, 0x22, 0x4A, 0x6B}, 0, 0, {41, 228, 177, 255}},
        {{0xF9, 0x38, 0x0B, 0x8E, 0xDB, 0x22, 0x4A, 0x6B}, 3, 1, {221, 51, 136, 255}},
        {{0x83, 0xF3, 0x9E, 0xA7, 0xAD, 0xBD, 0x0D, 0x74}, 1, 3, {92, 255, 109, 255}},
        {{0xA0, 0x95, 0xF2, 0x0F, 0x93, 0x95, 0x65, 0x0C}, 0, 0, {65, 20, 211, 255}},
        {{0xA0, 0x95, 0xF2, 0x0F, 0x93, 0x95, 0x65, 0x0C}, 3, 1, {65, 120, 164, 255}},
        {{0xA0, 0x95, 0xF2, 0x0F, 0x93, 0x95, 0x65, 0x0C}, 1, 3, {138, 67, 87, 255}},
    };
    for (const auto &sample : samples) {
        auto data = version3Header(kEtc2Rgb, 4, 4);
        data.insert(data.end(), sample.block.begin(), sample.block.end());
        REQUIRE_VALUE(result, Pvr::decode(data));
        CHECK_PIXEL(result->images[0], sample.x, sample.y, sample.color);
    }
}

TEST(version3Etc2PunchThrough) {
    // Differential mode with base colour 132 and the opaque bit unset. Texel (0, 0) has index 2
    // (transparent), (1, 0) index 0 (modifier 0), (0, 1) index 1 (+8), and (0, 2) index 3 (-8).
    auto data = version3Header(kEtc2RgbA1, 4, 4);
    data.insert(data.end(), {0x80, 0x80, 0x80, 0x00, 0x00, 0x05, 0x00, 0x06});
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK(result->images[0].format == "ETC2 RGB A1");
    CHECK_PIXEL(result->images[0], 0, 0, {0, 0, 0, 0});
    CHECK_PIXEL(result->images[0], 1, 0, {132, 132, 132, 255});
    CHECK_PIXEL(result->images[0], 0, 1, {140, 140, 140, 255});
    CHECK_PIXEL(result->images[0], 0, 2, {124, 124, 124, 255});
}

TEST(version3Etc2Rgba) {
    // The EAC alpha block has base 200, multiplier 2, table 0, and every index 4 (+2).
    auto data = version3Header(kEtc2Rgba, 4, 4);
    data.insert(data.end(), {0xC8, 0x20, 0x92, 0x49, 0x24, 0x92, 0x49, 0x24});
    data.insert(data.end(), {0xF0, 0x0F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK_EQ(result->images[0].bitsPerPixel, 8U);
    CHECK_PIXEL(result->images[0], 0, 0, {255, 2, 2, 204});
}

TEST(version3EacR11) {
    // Base 128, multiplier 1, table 0, and every index 0 (-3): 128 * 8 + 4 - 3 * 8 = 1004 of 2047.
    auto data = version3Header(kEacR11, 4, 4);
    data.insert(data.end(), {0x80, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK(result->images[0].format == "EAC R11");
    CHECK_PIXEL(result->images[0], 2, 2, {125, 125, 125, 255});

    // Signed: base -128 (read as -127), multiplier 1, and every index 7 (+14): -904 of 1023.
    auto signedData = withChannelType(version3Header(kEacR11, 4, 4), kSignedByteNormalized);
    signedData.insert(signedData.end(), {0x80, 0x10, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF});
    REQUIRE_VALUE(signedResult, Pvr::decode(signedData));
    CHECK(signedResult->images[0].format == "EAC R11 signed");
    CHECK_PIXEL(signedResult->images[0], 2, 2, {15, 15, 15, 255});
}

TEST(version3EacRg11) {
    // Red is 1004 of 2047 as above. Green saturates at 2047, and blue is reconstructed as Z.
    auto data = version3Header(kEacRg11, 4, 4);
    data.insert(data.end(), {0x80, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
    data.insert(data.end(), {0xFF, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF});
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK_EQ(result->images[0].bitsPerPixel, 8U);
    CHECK_PIXEL(result->images[0], 3, 3, {125, 255, 128, 255});
}

// BC6H and BC7.

TEST(version3Bc6h) {
    // Mode 3 with endpoint 0 at 0 and endpoint 1 at 462 of 1023 in every channel. Texel (0, 0)
    // selects endpoint 0 and texel (1, 0) endpoint 1. Endpoint 1 unquantises to half 0x3801
    // (0.5005).
    Bytes block(16);
    setBits(block, 0, 5, 3);
    for (unsigned channel = 0; channel < 3; ++channel) {
        setBits(block, 35 + 10 * channel, 10, 462);
    }
    setBits(block, 68, 4, 15);
    auto data = version3Header(kBc6h, 4, 4);
    data.insert(data.end(), block.begin(), block.end());
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK(result->images[0].format == "BC6H");
    CHECK_PIXEL(result->images[0], 0, 0, {0, 0, 0, 255});
    CHECK_PIXEL(result->images[0], 1, 0, {128, 128, 128, 255});

    // Signed: endpoint 0 at -231 and endpoint 1 at 231. Negative values are shown as 0, and 231
    // becomes half 0x3811 (0.5083).
    Bytes signedBlock(16);
    setBits(signedBlock, 0, 5, 3);
    for (unsigned channel = 0; channel < 3; ++channel) {
        setBits(signedBlock, 5 + 10 * channel, 10, 1024 - 231);
        setBits(signedBlock, 35 + 10 * channel, 10, 231);
    }
    setBits(signedBlock, 68, 4, 15);
    auto signedData = withChannelType(version3Header(kBc6h, 4, 4), kSignedFloat);
    signedData.insert(signedData.end(), signedBlock.begin(), signedBlock.end());
    REQUIRE_VALUE(signedResult, Pvr::decode(signedData));
    CHECK(signedResult->images[0].format == "BC6H signed");
    CHECK_PIXEL(signedResult->images[0], 0, 0, {0, 0, 0, 255});
    CHECK_PIXEL(signedResult->images[0], 1, 0, {130, 130, 130, 255});

    // Mode 19 is reserved and decodes to black.
    Bytes reserved(16);
    reserved[0] = 0x13;
    auto reservedData = version3Header(kBc6h, 4, 4);
    reservedData.insert(reservedData.end(), reserved.begin(), reserved.end());
    REQUIRE_VALUE(reservedResult, Pvr::decode(reservedData));
    CHECK_PIXEL(reservedResult->images[0], 2, 2, {0, 0, 0, 255});
}

TEST(version3Bc7Modes) {
    // One block of each mode. The expected texels match texture2ddecoder.
    struct Sample {
        Bytes block;
        Pvr::Color first;
        Pvr::Color second;
    };
    const Sample samples[] = {
        {{0xE7,
          0xDE,
          0xC7,
          0xF3,
          0xDF,
          0xAE,
          0xCC,
          0x8F,
          0x64,
          0x65,
          0x66,
          0x64,
          0x1A,
          0x7B,
          0xA2,
          0x66},
         {123, 255, 239, 255},
         {191, 100, 103, 255}},
        {{0x0E,
          0x30,
          0x11,
          0xFC,
          0x35,
          0x70,
          0x29,
          0x1C,
          0x57,
          0x99,
          0x0D,
          0x1A,
          0x00,
          0x91,
          0x26,
          0x89},
         {120, 125, 114, 255},
         {148, 62, 124, 255}},
        {{0x1C,
          0xF2,
          0x5D,
          0x9D,
          0x06,
          0x12,
          0xDF,
          0x35,
          0x9D,
          0x60,
          0x26,
          0xA2,
          0x40,
          0xF4,
          0x58,
          0x9A},
         {206, 33, 33, 255},
         {113, 111, 99, 255}},
        {{0x58,
          0x79,
          0x1F,
          0x1D,
          0xD9,
          0x7C,
          0xFE,
          0xFA,
          0x77,
          0x7A,
          0x7B,
          0x4F,
          0x15,
          0x24,
          0x1A,
          0xBF},
         {137, 231, 80, 255},
         {189, 231, 59, 255}},
        {{0x50,
          0xBD,
          0x43,
          0x7A,
          0xD4,
          0xB1,
          0x29,
          0x84,
          0x05,
          0x34,
          0xF3,
          0xF3,
          0x87,
          0x5C,
          0x25,
          0xB0},
         {239, 39, 57, 132},
         {239, 75, 82, 165}},
        {{0xA0,
          0xEA,
          0x06,
          0xC2,
          0x87,
          0x4C,
          0xFA,
          0xA4,
          0xDD,
          0x17,
          0xB2,
          0xD8,
          0x42,
          0x84,
          0x5D,
          0xE8},
         {152, 76, 146, 51},
         {213, 91, 145, 16}},
        {{0x40,
          0x5B,
          0xC5,
          0x39,
          0x88,
          0x8A,
          0xC7,
          0x80,
          0x54,
          0xA2,
          0x39,
          0x9C,
          0xCF,
          0xC9,
          0xFC,
          0xC2},
         {100, 136, 168, 171},
         {69, 67, 183, 81}},
        {{0x80,
          0x31,
          0xCE,
          0x3D,
          0xD1,
          0x66,
          0xBD,
          0xCD,
          0x3A,
          0x33,
          0x84,
          0x7E,
          0x5B,
          0xBB,
          0x07,
          0xFD},
         {199, 166, 182, 101},
         {130, 226, 210, 194}},
    };
    for (const auto &sample : samples) {
        auto data = version3Header(kBc7, 4, 4);
        data.insert(data.end(), sample.block.begin(), sample.block.end());
        REQUIRE_VALUE(result, Pvr::decode(data));
        CHECK_PIXEL(result->images[0], 0, 0, sample.first);
        CHECK_PIXEL(result->images[0], 3, 1, sample.second);
    }

    // A first byte of zero selects the reserved mode 8. The block decodes to transparent black.
    auto reserved = version3Header(kBc7, 4, 4);
    reserved.resize(reserved.size() + 16);
    REQUIRE_VALUE(result, Pvr::decode(reserved));
    CHECK(result->images[0].format == "BC7");
    CHECK_PIXEL(result->images[0], 1, 1, {0, 0, 0, 0});
}

// ASTC.

// A 4x4 block with a 4x4 grid of 2-bit weights (block mode 0x42), one partition, and endpoint mode
// @p endpointMode. The 8-bit colour values start at bit 17. Texel (1, 0) has weight 3 (64), texel
// (2, 0) weight 1 (21), and the others weight 0. Weights are stored from bit 127 down.
Bytes astcBlock(unsigned endpointMode, std::initializer_list<std::uint32_t> values) {
    Bytes block(16);
    setBits(block, 0, 11, 0x42);
    setBits(block, 13, 4, endpointMode);
    unsigned position = 17;
    for (const auto value : values) {
        setBits(block, position, 8, value);
        position += 8;
    }
    setBits(block, 124, 2, 3);
    setBits(block, 123, 1, 1);
    return block;
}

TEST(version3AstcLdr) {
    // Endpoint mode 8 (RGB, direct) from (10, 20, 30) to (200, 150, 100). Each channel is
    // interpolated as a UNORM16 value, of which the top 8 bits are kept.
    const auto block = astcBlock(8, {10, 200, 20, 150, 30, 100});
    auto data = version3Header(kAstc4x4, 4, 4);
    data.insert(data.end(), block.begin(), block.end());
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK(result->images[0].format == "ASTC 4x4");
    CHECK_EQ(result->images[0].bitsPerPixel, 8U);
    CHECK_PIXEL(result->images[0], 0, 0, {10, 20, 30, 255});
    CHECK_PIXEL(result->images[0], 1, 0, {200, 150, 100, 255});
    CHECK_PIXEL(result->images[0], 2, 0, {72, 62, 53, 255});
}

TEST(version3AstcHdr) {
    // Endpoint mode 2 (HDR luminance) with values 0x70 and 0x74, which become 0x700 and 0x740.
    // These convert to the half floats 0x3800 (0.5) and 0x39C0 (0.71875).
    const auto block = astcBlock(2, {0x70, 0x74});
    auto data = version3Header(kAstc4x4, 4, 4);
    data.insert(data.end(), block.begin(), block.end());
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK_PIXEL(result->images[0], 0, 0, {128, 128, 128, 255});
    CHECK_PIXEL(result->images[0], 1, 0, {183, 183, 183, 255});
}

TEST(version3AstcVoidExtentAndErrors) {
    // A void-extent block with LDR UNORM16 colour (0x8000, 0, 0xFFFF, 0xFFFF) and no extent.
    Bytes voidExtent(16);
    setBits(voidExtent, 0, 12, 0xDFC);
    for (unsigned i = 0; i < 4; ++i) {
        setBits(voidExtent, 12 + 13 * i, 13, 0x1FFF);
    }
    setBits(voidExtent, 64, 16, 0x8000);
    setBits(voidExtent, 96, 16, 0xFFFF);
    setBits(voidExtent, 112, 16, 0xFFFF);
    // A block of zeros has a reserved block mode, and decodes to opaque magenta.
    const Bytes reserved(16);
    auto data = version3Header(kAstc4x4, 8, 4);
    data.insert(data.end(), voidExtent.begin(), voidExtent.end());
    data.insert(data.end(), reserved.begin(), reserved.end());
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK_PIXEL(result->images[0], 3, 3, {128, 0, 255, 255});
    CHECK_PIXEL(result->images[0], 4, 0, {255, 0, 255, 255});

    auto truncated = version3Header(kAstc12x12, 13, 13);
    truncated.resize(truncated.size() + 16 * 3);
    const auto failure = Pvr::decode(truncated);
    CHECK(!failure);
    CHECK(failure.error().code == Pvr::ErrorCode::Truncated);
}

// PVRTC-II.

TEST(version3Pvrtc2) {
    // One opaque 4 bpp word with colour A pure red, colour B black, and every modulation value 0,
    // which selects colour A. The single word wraps around the texture.
    auto data = version3Header(kPvrtc2FourBit, 4, 4);
    appendU64(data, (std::uint64_t{1} << 63) | (std::uint64_t{0x1F} << 42));
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK(result->images[0].format == "PVRTC-II 4bpp");
    CHECK_EQ(result->images[0].bitsPerPixel, 4U);
    CHECK_PIXEL(result->images[0], 0, 0, {255, 0, 0, 255});
    CHECK_PIXEL(result->images[0], 3, 3, {255, 0, 0, 255});

    auto truncated = version3Header(kPvrtc2FourBit, 8, 8);
    appendU64(truncated, 0);
    const auto failure = Pvr::decode(truncated);
    CHECK(!failure);
    CHECK(failure.error().code == Pvr::ErrorCode::Truncated);
}

// Dreamcast.

TEST(dreamcastTwiddledWithGlobalIndex) {
    // 2x2 RGB565 in storage order: (0, 0) red, (0, 1) green, (1, 0) blue, then (1, 1) white.
    Bytes body;
    for (const auto value : {0xF800U, 0x07E0U, 0x001FU, 0xFFFFU}) {
        appendU16(body, value);
    }
    Bytes data;
    appendText(data, "GBIX");
    appendU32(data, 8);
    appendU64(data, 1234);
    const auto chunk = pvrtChunk(0x01, 0x01, 2, 2, body);
    data.insert(data.end(), chunk.begin(), chunk.end());
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK(result->container == Pvr::Container::Dreamcast);
    const auto &image = result->images[0];
    CHECK(image.format == "RGB565, twiddled, global index 1234");
    CHECK_PIXEL(image, 0, 0, {0xFF, 0, 0, 0xFF});
    CHECK_PIXEL(image, 0, 1, {0, 0xFF, 0, 0xFF});
    CHECK_PIXEL(image, 1, 0, {0, 0, 0xFF, 0xFF});
    CHECK_PIXEL(image, 1, 1, {0xFF, 0xFF, 0xFF, 0xFF});
}

TEST(dreamcastArgbFormats) {
    Bytes body;
    // ARGB1555 red with the alpha bit clear.
    appendU16(body, 0x7C00);
    REQUIRE_VALUE(transparent, Pvr::decode(pvrtChunk(0x00, 0x09, 1, 1, body)));
    CHECK_PIXEL(transparent->images[0], 0, 0, {0xFF, 0, 0, 0});
    body.clear();
    // Opaque ARGB4444 green.
    appendU16(body, 0xF0F0);
    REQUIRE_VALUE(opaque, Pvr::decode(pvrtChunk(0x02, 0x09, 1, 1, body)));
    CHECK_PIXEL(opaque->images[0], 0, 0, {0, 0xFF, 0, 0xFF});
}

TEST(dreamcastTwiddledRectangle) {
    // 4x2 as two 2x2 twiddled blocks side by side. Each texel's red field is x + 4y.
    Bytes body(16);
    for (std::uint32_t y = 0; y < 2; ++y) {
        for (std::uint32_t x = 0; x < 4; ++x) {
            const auto index = (x / 2) * 4 + morton(x % 2, y);
            const auto value = static_cast<std::uint16_t>((x + 4 * y) << 11);
            body[index * 2] = static_cast<std::uint8_t>(value);
            body[index * 2 + 1] = static_cast<std::uint8_t>(value >> 8);
        }
    }
    REQUIRE_VALUE(result, Pvr::decode(pvrtChunk(0x01, 0x0D, 4, 2, body)));
    for (std::uint32_t y = 0; y < 2; ++y) {
        for (std::uint32_t x = 0; x < 4; ++x) {
            const auto field = x + 4 * y;
            const auto red = static_cast<std::uint8_t>((field << 3) | (field >> 2));
            CHECK_PIXEL(result->images[0], x, y, {red, 0, 0, 0xFF});
        }
    }
}

TEST(dreamcastMipmapsUseLastLevel) {
    // 2x2 with mipmaps: 2 bytes of padding, the 1x1 level (blue), then the 2x2 level (red).
    Bytes body;
    appendU16(body, 0);
    appendU16(body, 0x001F);
    for (int i = 0; i < 4; ++i) {
        appendU16(body, 0xF800);
    }
    REQUIRE_VALUE(result, Pvr::decode(pvrtChunk(0x01, 0x02, 2, 2, body)));
    CHECK_PIXEL(result->images[0], 1, 1, {0xFF, 0, 0, 0xFF});
}

TEST(dreamcastVectorQuantized) {
    // 4x4 with a 256-entry codebook. Entry 1 is red, green, blue, and white in twiddled order.
    Bytes body(256 * 8);
    const std::uint16_t entry[] = {0xF800, 0x07E0, 0x001F, 0xFFFF};
    for (int i = 0; i < 4; ++i) {
        body[8 + i * 2] = static_cast<std::uint8_t>(entry[i]);
        body[8 + i * 2 + 1] = static_cast<std::uint8_t>(entry[i] >> 8);
    }
    // Block (0, 0) uses entry 1 and the other blocks entry 0.
    body.insert(body.end(), {1, 0, 0, 0});
    REQUIRE_VALUE(result, Pvr::decode(pvrtChunk(0x01, 0x03, 4, 4, body)));
    const auto &image = result->images[0];
    CHECK(image.format == "RGB565, VQ");
    CHECK_PIXEL(image, 0, 0, {0xFF, 0, 0, 0xFF});
    CHECK_PIXEL(image, 0, 1, {0, 0xFF, 0, 0xFF});
    CHECK_PIXEL(image, 1, 0, {0, 0, 0xFF, 0xFF});
    CHECK_PIXEL(image, 1, 1, {0xFF, 0xFF, 0xFF, 0xFF});
    CHECK_PIXEL(image, 3, 3, {0, 0, 0, 0xFF});
}

TEST(dreamcastPalettized) {
    // 2x2 at 4 bpp: indices 0, 1, 2, and 3 in twiddled order, low nibble first.
    const Bytes body = {0x10, 0x32};
    REQUIRE_VALUE(gray, Pvr::decode(pvrtChunk(0x02, 0x05, 2, 2, body)));
    CHECK(gray->images[0].format.find("no palette") != std::string::npos);
    // Index 3 of 16.
    CHECK_PIXEL(gray->images[0], 1, 1, {51, 51, 51, 0xFF});

    Bytes palette;
    appendText(palette, "PVPL");
    appendU32(palette, 8 + 4 * 2);
    palette.insert(palette.end(), {0x02, 0x00});
    appendU16(palette, 0);
    appendU16(palette, 0);
    appendU16(palette, 4);
    for (const auto value : {0xF000U, 0xFF00U, 0xF0F0U, 0xF00FU}) {
        appendU16(palette, value);
    }
    REQUIRE_VALUE(colors, Pvr::decodePalette(palette));
    CHECK_EQ(colors->size(), std::size_t{4});
    Pvr::Options options;
    options.palette = *colors;
    REQUIRE_VALUE(result, Pvr::decode(pvrtChunk(0x02, 0x05, 2, 2, body), options));
    CHECK_PIXEL(result->images[0], 0, 1, {0xFF, 0, 0, 0xFF});
    CHECK_PIXEL(result->images[0], 1, 1, {0, 0, 0xFF, 0xFF});
}

TEST(dreamcastYuv422) {
    // Y = 128 with neutral chroma is mid grey.
    Bytes body;
    appendU16(body, 0x8080);
    appendU16(body, 0x8080);
    REQUIRE_VALUE(result, Pvr::decode(pvrtChunk(0x03, 0x09, 2, 1, body)));
    CHECK_PIXEL(result->images[0], 1, 0, {128, 128, 128, 0xFF});
}

TEST(dreamcastPackWithTruncatedLastEntry) {
    Bytes body;
    for (int i = 0; i < 4; ++i) {
        appendU16(body, 0x07E0);
    }
    const auto first = pvrtChunk(0x01, 0x01, 2, 2, body);
    const auto second = pvrtChunk(0x01, 0x09, 2, 2, body);
    Bytes data;
    // Three table slots: two entries and the zero terminator.
    appendU32(data, 24);
    appendU32(data, static_cast<std::uint32_t>(first.size()));
    appendU32(data, static_cast<std::uint32_t>(24 + first.size()));
    // The last size is overstated by 8 bytes, as in Incoming.
    appendU32(data, static_cast<std::uint32_t>(second.size() + 8));
    appendU32(data, 0);
    appendU32(data, 0);
    data.insert(data.end(), first.begin(), first.end());
    data.insert(data.end(), second.begin(), second.end());
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK(result->container == Pvr::Container::DreamcastPack);
    CHECK_EQ(result->images.size(), std::size_t{2});
    CHECK(result->failures.empty());
    CHECK(result->images[1].format.starts_with("texture 1:"));
    CHECK_PIXEL(result->images[1], 1, 1, {0, 0xFF, 0, 0xFF});

    REQUIRE_VALUE(sheet, Pvr::contactSheet(result->images, 4));
    CHECK_EQ(sheet->width, 2U + 4U + 2U);
    CHECK_EQ(sheet->height, 2U);
}

TEST(dreamcastPackReportsBadEntries) {
    const auto good = pvrtChunk(0x01, 0x01, 2, 2, Bytes(8));
    Bytes data;
    appendU32(data, 16);
    appendU32(data, static_cast<std::uint32_t>(good.size()));
    // An offset outside the pack.
    appendU32(data, 0xFFFFFF);
    appendU32(data, 4);
    data.insert(data.end(), good.begin(), good.end());
    REQUIRE_VALUE(result, Pvr::decode(data));
    CHECK_EQ(result->images.size(), std::size_t{1});
    CHECK_EQ(result->failures.size(), std::size_t{1});
    CHECK_EQ(result->failures[0].position, std::size_t{1});
}

// Robustness.

TEST(rejectsGarbageAndTruncation) {
    const Bytes garbage = {'n', 'o', 'p', 'e', 0, 1, 2};
    CHECK(!Pvr::detect(garbage));
    const auto unrecognized = Pvr::decode(garbage);
    CHECK(!unrecognized);
    CHECK(unrecognized.error().code == Pvr::ErrorCode::Unrecognized);
    CHECK(!Pvr::decode(Bytes{}));

    auto truncated = legacyHeader(64, 64, 0x12, 64 * 64 * 4, 32, {0, 0, 0, 0});
    truncated.resize(truncated.size() + 100);
    const auto shortData = Pvr::decode(truncated);
    CHECK(!shortData);
    CHECK(shortData.error().code == Pvr::ErrorCode::Truncated);

    const Bytes body(8);
    CHECK(!Pvr::decode(pvrtChunk(0x01, 0x01, 64, 64, body)));
    const auto unknownPixel = Pvr::decode(pvrtChunk(0x07, 0x01, 2, 2, body));
    CHECK(!unknownPixel);
    CHECK(unknownPixel.error().code == Pvr::ErrorCode::Unsupported);
    CHECK(!Pvr::decode(pvrtChunk(0x01, 0x7F, 2, 2, body)));
    // Twiddled textures need power-of-two dimensions.
    CHECK(!Pvr::decode(pvrtChunk(0x01, 0x01, 3, 3, Bytes(18))));
}

TEST(enforcesSizeLimits) {
    const auto data = legacyHeader(4096, 4096, 0x12, 4096U * 4096 * 4, 32, {0, 0, 0, 0});
    Pvr::Options options;
    options.maxDimension = 1024;
    const auto result = Pvr::decode(data, options);
    CHECK(!result);
    CHECK(result.error().code == Pvr::ErrorCode::TooLarge);
}

TEST(contactSheetRejectsPaddingThatWouldWrap) {
    // Seven images take three columns and three rows. In each dimension, two gaps of 0x80000001
    // wrap to 2 in 32-bit arithmetic.
    const std::vector<Pvr::Image> images(7, Pvr::Image{1, 1, Bytes(4), {}});
    const auto sheet = Pvr::contactSheet(images, 0x80000001U);
    CHECK(!sheet);
    CHECK(sheet.error().code == Pvr::ErrorCode::TooLarge);
}

} // namespace

int main(int argc, char *argv[]) {
    int run = 0;
    int failed = 0;
    for (const auto &test : registry()) {
        if (argc > 1 && test.name != argv[1]) {
            continue;
        }
        ++run;
        currentFailure.clear();
        test.body();
        if (currentFailure.empty()) {
            fmt::print("ok   {}\n", test.name);
        } else {
            ++failed;
            fmt::print("FAIL {}\n  {}\n", test.name, currentFailure);
        }
    }
    fmt::print("{}/{} passed\n", run - failed, run);
    return failed != 0 || run == 0 ? EXIT_FAILURE : EXIT_SUCCESS;
}
