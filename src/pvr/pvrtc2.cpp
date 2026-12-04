// PVRTC-II has no complete public specification. The layout, the modulation modes, and the local
// palette table follow the PVRTC chapter of the Khronos Data Format Specification
// (https://github.com/KhronosGroup/DataFormat/blob/main/pvrtc.txt). That chapter derives from the
// Imagination PVRTC Texture Compression User Guide. The colour bit fields and their expansion
// match the PVRTC2 block structure in Basis Universal (basisu_transcoder.cpp and
// basisu_gpu_texture.cpp). The parts shared with PVRTC 1 match PVRTDecompress.cpp in the PowerVR
// Native SDK.

#include <array>
#include <cstdint>
#include <vector>

#include "internal.h"

namespace Pvr::Detail {

namespace {

constexpr unsigned kBlockHeight = 4;
constexpr unsigned kTwoBitBlockWidth = 8;
constexpr unsigned kFourBitBlockWidth = 4;
constexpr std::size_t kWordSize = 8;
constexpr unsigned kChannelCount = 4;
constexpr unsigned kAlphaChannel = 3;
constexpr unsigned kOpaqueAlpha = 0xF;
constexpr unsigned kWeightScale = 8;
constexpr unsigned kPunchThroughIndex = 2;
constexpr unsigned kModulationFlagBit = 0;
constexpr unsigned kHardTransitionBit = 15;
constexpr unsigned kOpacityBit = 31;
constexpr unsigned kCenterFlagBit = 20;
constexpr unsigned kCenterValueBit = 21;
constexpr std::array<unsigned, 4> kStandardWeights{0, 3, 5, 8};
constexpr std::array<unsigned, 4> kPunchThroughWeights{0, 4, 4, 8};

// A base colour with 5-bit red, green, and blue channels and a 4-bit alpha channel.
using LowColor = std::array<unsigned, kChannelCount>;

// One decoded 64-bit word.
struct Word {
    LowColor colorA{};
    LowColor colorB{};
    std::uint32_t modulation{};
    bool modulationFlag{};
    bool hardTransition{};
};

// The words of an image and the block geometry.
struct Grid {
    std::vector<Word> words;
    std::int64_t blocksX{};
    std::int64_t blocksY{};
    std::int64_t blockWidth{};
    bool twoBitsPerPixel{};
};

// Weight of colour B out of kWeightScale, and whether the texel is punch-through.
struct Modulation {
    unsigned weight{};
    bool punchThrough{};
};

// Colours available in local palette mode, from the words P (top left), Q (top right), R (bottom
// left), and S (bottom right) of the hard transition region.
enum class PaletteEntry : std::uint8_t { Pa, Pb, Qa, Qb, Ra, Rb, Sa, Sb };

using PaletteRow = std::array<std::array<PaletteEntry, 4>, 4>;

// Local palette colour for each modulation value, indexed by row, then column, inside the hard
// transition region. The entry for the top left texel is unused because that texel blends the
// colours of word P.
constexpr std::array<PaletteRow, 4> kLocalPalette{{
    {{{PaletteEntry::Pa, PaletteEntry::Pb, PaletteEntry::Qa, PaletteEntry::Qb},
      {PaletteEntry::Pa, PaletteEntry::Pb, PaletteEntry::Qa, PaletteEntry::Qb},
      {PaletteEntry::Pa, PaletteEntry::Pb, PaletteEntry::Qa, PaletteEntry::Qb},
      {PaletteEntry::Pa, PaletteEntry::Pb, PaletteEntry::Qa, PaletteEntry::Qb}}},
    {{{PaletteEntry::Pa, PaletteEntry::Pb, PaletteEntry::Ra, PaletteEntry::Rb},
      {PaletteEntry::Pa, PaletteEntry::Pb, PaletteEntry::Qa, PaletteEntry::Rb},
      {PaletteEntry::Pa, PaletteEntry::Pb, PaletteEntry::Qa, PaletteEntry::Qb},
      {PaletteEntry::Sa, PaletteEntry::Pb, PaletteEntry::Qa, PaletteEntry::Qb}}},
    {{{PaletteEntry::Pa, PaletteEntry::Pb, PaletteEntry::Ra, PaletteEntry::Rb},
      {PaletteEntry::Pa, PaletteEntry::Pb, PaletteEntry::Ra, PaletteEntry::Rb},
      {PaletteEntry::Pa, PaletteEntry::Sb, PaletteEntry::Ra, PaletteEntry::Qb},
      {PaletteEntry::Sa, PaletteEntry::Sb, PaletteEntry::Qa, PaletteEntry::Qb}}},
    {{{PaletteEntry::Pa, PaletteEntry::Pb, PaletteEntry::Ra, PaletteEntry::Rb},
      {PaletteEntry::Pa, PaletteEntry::Sb, PaletteEntry::Ra, PaletteEntry::Rb},
      {PaletteEntry::Sa, PaletteEntry::Sb, PaletteEntry::Ra, PaletteEntry::Rb},
      {PaletteEntry::Sa, PaletteEntry::Sb, PaletteEntry::Ra, PaletteEntry::Qb}}},
}};

unsigned field(std::uint32_t bits, unsigned shift, unsigned width) {
    return (bits >> shift) & ((1U << width) - 1);
}

bool flag(std::uint32_t bits, unsigned position) {
    return ((bits >> position) & 1) != 0;
}

unsigned widen4To5(unsigned value) {
    return (value << 1) | (value >> 3);
}

unsigned widen3To5(unsigned value) {
    return (value << 2) | (value >> 1);
}

// Colour A occupies bits 1 to 14 and colour B bits 16 to 30 of the upper 32 bits. A single opacity
// flag selects RGB 554 and 555, or ARGB 3443 and 3444. The 3-bit alpha of colour B gains a low bit
// of 1 rather than 0.
Word parseWord(Bytes data) {
    const auto colors = loadU32(data, 4);
    Word word;
    word.modulation = loadU32(data, 0);
    word.modulationFlag = flag(colors, kModulationFlagBit);
    word.hardTransition = flag(colors, kHardTransitionBit);
    if (flag(colors, kOpacityBit)) {
        word.colorA = {field(colors, 10, 5),
                       field(colors, 5, 5),
                       widen4To5(field(colors, 1, 4)),
                       kOpaqueAlpha};
        word.colorB = {
            field(colors, 26, 5), field(colors, 21, 5), field(colors, 16, 5), kOpaqueAlpha};
    } else {
        word.colorA = {widen4To5(field(colors, 8, 4)),
                       widen4To5(field(colors, 4, 4)),
                       widen3To5(field(colors, 1, 3)),
                       field(colors, 12, 3) << 1};
        word.colorB = {widen4To5(field(colors, 24, 4)),
                       widen4To5(field(colors, 20, 4)),
                       widen4To5(field(colors, 16, 4)),
                       (field(colors, 28, 3) << 1) | 1};
    }
    return word;
}

std::int64_t floorDivide(std::int64_t value, std::int64_t divisor) {
    const auto quotient = value / divisor;
    return (value % divisor != 0 && value < 0) ? quotient - 1 : quotient;
}

std::int64_t wrap(std::int64_t value, std::int64_t size) {
    const auto remainder = value % size;
    return remainder < 0 ? remainder + size : remainder;
}

// The word at block coordinates that wrap at the edges of the image.
const Word &wordAt(const Grid &grid, std::int64_t blockX, std::int64_t blockY) {
    return grid.words[static_cast<std::size_t>(wrap(blockY, grid.blocksY) * grid.blocksX +
                                               wrap(blockX, grid.blocksX))];
}

// The word that covers a texel, with texel coordinates that wrap at the edges of the image.
const Word &wordCovering(const Grid &grid, std::int64_t x, std::int64_t y) {
    return wordAt(grid, floorDivide(x, grid.blockWidth), floorDivide(y, kBlockHeight));
}

// The 2-bit value of a stored texel in 2 bpp interpolated modulation mode. The texels at (0, 0)
// and, when bit 0 is set, (4, 2) have one stored bit. The decoder duplicates that bit.
unsigned storedTwoBitValue(const Word &word, unsigned localX, unsigned localY) {
    auto bits = word.modulation;
    if (flag(bits, 0)) {
        bits = flag(bits, kCenterValueBit) ? bits | (1U << kCenterFlagBit) :
                                             bits & ~(1U << kCenterFlagBit);
    }
    bits = flag(bits, 1) ? bits | 1U : bits & ~1U;
    return field(bits, (localY * kTwoBitBlockWidth + localX) / 2 * 2, 2);
}

// The weight of a texel that has stored modulation data in 2 bpp. In interpolated mode, a texel on
// the checkerboard has a stored value.
unsigned storedTwoBitWeight(const Grid &grid, std::int64_t x, std::int64_t y) {
    const auto &word = wordCovering(grid, x, y);
    const auto localX = static_cast<unsigned>(wrap(x, kTwoBitBlockWidth));
    const auto localY = static_cast<unsigned>(wrap(y, kBlockHeight));
    if (!word.modulationFlag) {
        return flag(word.modulation, localY * kTwoBitBlockWidth + localX) ? kWeightScale : 0;
    }
    return kStandardWeights[storedTwoBitValue(word, localX, localY)];
}

unsigned twoBitWeight(const Grid &grid, std::int64_t x, std::int64_t y) {
    const auto &word = wordCovering(grid, x, y);
    if (!word.modulationFlag || ((x + y) & 1) == 0) {
        return storedTwoBitWeight(grid, x, y);
    }
    const auto left = storedTwoBitWeight(grid, x - 1, y);
    const auto right = storedTwoBitWeight(grid, x + 1, y);
    const auto above = storedTwoBitWeight(grid, x, y - 1);
    const auto below = storedTwoBitWeight(grid, x, y + 1);
    if (!flag(word.modulation, 0)) {
        return (left + right + above + below + 2) / 4;
    }
    if (flag(word.modulation, kCenterFlagBit)) {
        return (above + below + 1) / 2;
    }
    return (left + right + 1) / 2;
}

unsigned fourBitIndex(const Word &word, std::int64_t x, std::int64_t y) {
    const auto localX = static_cast<unsigned>(wrap(x, kFourBitBlockWidth));
    const auto localY = static_cast<unsigned>(wrap(y, kBlockHeight));
    return field(word.modulation, (localY * kFourBitBlockWidth + localX) * 2, 2);
}

// Modulation outside local palette mode. Punch-through applies to 4 bpp words with the
// modulation flag set.
Modulation modulationAt(const Grid &grid, std::int64_t x, std::int64_t y) {
    if (grid.twoBitsPerPixel) {
        return {twoBitWeight(grid, x, y), false};
    }
    const auto &word = wordCovering(grid, x, y);
    const auto index = fourBitIndex(word, x, y);
    if (word.modulationFlag) {
        return {kPunchThroughWeights[index], index == kPunchThroughIndex};
    }
    return {kStandardWeights[index], false};
}

// Bilinear upscale of four base colours at offset (offsetX, offsetY) from the sample of P. The
// weighted sum has 4 fractional bits in 4 bpp and 5 in 2 bpp before reduction to 8 bits.
Color interpolate(const std::array<const LowColor *, 4> &corners,
                  std::int64_t offsetX,
                  std::int64_t offsetY,
                  std::int64_t blockWidth) {
    const auto colorShift = blockWidth == kTwoBitBlockWidth ? 2U : 1U;
    const auto alphaShift = colorShift - 1;
    const std::array<std::int64_t, 4> weights{(blockWidth - offsetX) * (kBlockHeight - offsetY),
                                              offsetX * (kBlockHeight - offsetY),
                                              (blockWidth - offsetX) * offsetY,
                                              offsetX * offsetY};
    Color result{};
    for (unsigned channel = 0; channel < kChannelCount; ++channel) {
        std::int64_t sum = 0;
        for (unsigned corner = 0; corner < corners.size(); ++corner) {
            sum += static_cast<std::int64_t>((*corners[corner])[channel]) * weights[corner];
        }
        result[channel] = static_cast<std::uint8_t>(
            channel == kAlphaChannel ? (sum >> alphaShift) + (sum >> (alphaShift + 4)) :
                                       (sum >> colorShift) + (sum >> (colorShift + 5)));
    }
    return result;
}

Color expand(const LowColor &color) {
    Color result{};
    for (unsigned channel = 0; channel < kAlphaChannel; ++channel) {
        result[channel] = static_cast<std::uint8_t>((color[channel] << 3) | (color[channel] >> 2));
    }
    result[kAlphaChannel] =
        static_cast<std::uint8_t>((color[kAlphaChannel] << 4) | color[kAlphaChannel]);
    return result;
}

Color modulate(const Color &colorA, const Color &colorB, unsigned weight) {
    Color result{};
    for (unsigned channel = 0; channel < kChannelCount; ++channel) {
        result[channel] = static_cast<std::uint8_t>(
            (colorA[channel] * (kWeightScale - weight) + colorB[channel] * weight) / kWeightScale);
    }
    return result;
}

Color paletteColor(const std::array<const Word *, 4> &corners, PaletteEntry entry) {
    const auto index = static_cast<unsigned>(entry);
    const auto &word = *corners[index / 2];
    return expand(index % 2 == 0 ? word.colorA : word.colorB);
}

Color decodeTexel(const Grid &grid, std::int64_t x, std::int64_t y) {
    const auto halfWidth = grid.blockWidth / 2;
    const auto lowX = floorDivide(x - halfWidth, grid.blockWidth);
    const auto lowY = floorDivide(y - kBlockHeight / 2, kBlockHeight);
    const auto offsetX = x - halfWidth - lowX * grid.blockWidth;
    const auto offsetY = y - kBlockHeight / 2 - lowY * kBlockHeight;
    const std::array<const Word *, 4> corners{&wordAt(grid, lowX, lowY),
                                              &wordAt(grid, lowX + 1, lowY),
                                              &wordAt(grid, lowX, lowY + 1),
                                              &wordAt(grid, lowX + 1, lowY + 1)};
    // The hard transition flag of P covers the region between the samples of P, Q, R, and S. The
    // modulation flag comes from the word that covers the texel.
    if (!corners[0]->hardTransition) {
        const auto modulation = modulationAt(grid, x, y);
        if (modulation.punchThrough) {
            return Color{};
        }
        const auto colorA = interpolate(
            {&corners[0]->colorA, &corners[1]->colorA, &corners[2]->colorA, &corners[3]->colorA},
            offsetX,
            offsetY,
            grid.blockWidth);
        const auto colorB = interpolate(
            {&corners[0]->colorB, &corners[1]->colorB, &corners[2]->colorB, &corners[3]->colorB},
            offsetX,
            offsetY,
            grid.blockWidth);
        return modulate(colorA, colorB, modulation.weight);
    }
    const auto &word = wordCovering(grid, x, y);
    if (!grid.twoBitsPerPixel && word.modulationFlag) {
        const auto index = fourBitIndex(word, x, y);
        if (offsetX == 0 && offsetY == 0) {
            return modulate(
                expand(corners[0]->colorA), expand(corners[0]->colorB), kStandardWeights[index]);
        }
        return paletteColor(corners, kLocalPalette[offsetY][offsetX][index]);
    }
    // Non-interpolated mode uses the colours of the word that covers the texel.
    return modulate(expand(word.colorA), expand(word.colorB), modulationAt(grid, x, y).weight);
}

} // namespace

std::expected<void, Error> decodePvrtc2(Bytes data, bool twoBitsPerPixel, Image &image) {
    Grid grid;
    grid.twoBitsPerPixel = twoBitsPerPixel;
    grid.blockWidth = twoBitsPerPixel ? kTwoBitBlockWidth : kFourBitBlockWidth;
    grid.blocksX = (static_cast<std::int64_t>(image.width) + grid.blockWidth - 1) / grid.blockWidth;
    grid.blocksY = (static_cast<std::int64_t>(image.height) + kBlockHeight - 1) / kBlockHeight;
    const auto wordCount = static_cast<std::size_t>(grid.blocksX * grid.blocksY);
    const auto body = slice(data, 0, wordCount * kWordSize, "PVRTC-II data");
    if (!body) {
        return std::unexpected(body.error());
    }
    grid.words.reserve(wordCount);
    for (std::size_t i = 0; i < wordCount; ++i) {
        grid.words.push_back(parseWord(body->subspan(i * kWordSize, kWordSize)));
    }
    for (std::uint32_t y = 0; y < image.height; ++y) {
        for (std::uint32_t x = 0; x < image.width; ++x) {
            setPixel(image, x, y, decodeTexel(grid, x, y));
        }
    }
    return {};
}

} // namespace Pvr::Detail
