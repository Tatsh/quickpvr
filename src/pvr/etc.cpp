#include <algorithm>
#include <array>

#include "internal.h"

// Bit positions and tables follow the Khronos Data Format Specification 1.3, sections 21 (ETC1)
// and 22 (ETC2 and EAC). Bit 63 is the most significant bit of the first byte of a block.

namespace Pvr::Detail {

namespace {

constexpr unsigned kBlockSide = 4;
constexpr unsigned kChannelCount = 4;
constexpr unsigned kAlphaChannel = 3;
constexpr std::uint8_t kOpaque = 255;
constexpr std::size_t kBlockSize = 8;
constexpr int kMaxByte = 255;
constexpr int kDifferentialMax = 31;
constexpr unsigned kIndexBitsPerTexel = 3;
constexpr unsigned kEacIndexTop = 45;
constexpr int kEac11Max = 2047;
constexpr int kEac11SignedMax = 1023;
constexpr int kEac11Scale = 8;
constexpr int kEac11Bias = 4;

// Intensity modifiers of the individual and differential modes as (a, b) (Table 126). A pixel
// index of 0 selects +a, 1 selects +b, 2 selects -a, and 3 selects -b (Table 127).
constexpr std::array<std::array<int, 2>, 8> kIntensityModifiers = {
    {{2, 8}, {5, 17}, {9, 29}, {13, 42}, {18, 60}, {24, 80}, {33, 106}, {47, 183}}};

// Distances of the T and H modes (Table 131).
constexpr std::array<int, 8> kDistances = {3, 6, 11, 16, 23, 32, 41, 64};

// Modifiers of EAC blocks, by table index and pixel index (Table 133).
constexpr std::array<std::array<int, 8>, 16> kEacModifiers = {{
    {-3, -6, -9, -15, 2, 5, 8, 14},
    {-3, -7, -10, -13, 2, 6, 9, 12},
    {-2, -5, -8, -13, 1, 4, 7, 12},
    {-2, -4, -6, -13, 1, 3, 5, 12},
    {-3, -6, -8, -12, 2, 5, 7, 11},
    {-3, -7, -9, -11, 2, 6, 8, 10},
    {-4, -7, -8, -11, 3, 6, 7, 10},
    {-3, -5, -8, -11, 2, 4, 7, 10},
    {-2, -6, -8, -10, 1, 5, 7, 9},
    {-2, -5, -8, -10, 1, 4, 7, 9},
    {-2, -4, -8, -10, 1, 3, 7, 9},
    {-2, -5, -7, -10, 1, 4, 6, 9},
    {-3, -4, -7, -10, 2, 3, 6, 9},
    {-1, -2, -3, -10, 0, 1, 2, 9},
    {-4, -6, -8, -9, 3, 5, 7, 8},
    {-3, -5, -7, -9, 2, 4, 6, 8},
}};

using Rgb = std::array<int, 3>;

std::uint64_t loadBigEndian(Bytes block) {
    std::uint64_t word = 0;
    for (std::size_t i = 0; i < kBlockSize; ++i) {
        word = (word << 8) | block[i];
    }
    return word;
}

// The @p count bits of @p word whose most significant bit is bit @p high.
unsigned field(std::uint64_t word, unsigned high, unsigned count) {
    return static_cast<unsigned>((word >> (high + 1 - count)) & ((std::uint64_t{1} << count) - 1));
}

int expand(unsigned value, unsigned bits) {
    return expandBits(value, bits);
}

std::uint8_t clampByte(int value) {
    return static_cast<std::uint8_t>(std::clamp(value, 0, kMaxByte));
}

// Texels are numbered down each column (index x * 4 + y). Bit 16 + index is the most significant
// bit of the pixel index, and bit index is the least significant bit.
unsigned pixelIndex(std::uint64_t word, unsigned x, unsigned y) {
    const auto texel = x * kBlockSide + y;
    return static_cast<unsigned>(((word >> (16 + texel)) & 1) << 1 | ((word >> texel) & 1));
}

void store(TexelBlock &out, unsigned x, unsigned y, const Rgb &color, std::uint8_t alpha) {
    auto *texel = out.data() + (y * kBlockSide + x) * kChannelCount;
    if (alpha == 0) {
        std::fill(texel, texel + kChannelCount, std::uint8_t{0});
        return;
    }
    for (unsigned c = 0; c < 3; ++c) {
        texel[c] = clampByte(color[c]);
    }
    texel[kAlphaChannel] = alpha;
}

Rgb offset(const Rgb &color, int amount) {
    return {color[0] + amount, color[1] + amount, color[2] + amount};
}

// T and H modes select one of four paint colours per texel. With punch-through alpha and the
// opaque bit unset, pixel index 2 is transparent.
void storePaintColors(std::uint64_t word,
                      const std::array<Rgb, 4> &paint,
                      bool transparentAllowed,
                      TexelBlock &out) {
    for (unsigned y = 0; y < kBlockSide; ++y) {
        for (unsigned x = 0; x < kBlockSide; ++x) {
            const auto index = pixelIndex(word, x, y);
            store(out, x, y, paint[index], transparentAllowed && index == 2 ? 0 : kOpaque);
        }
    }
}

void decodeTMode(std::uint64_t word, bool transparentAllowed, TexelBlock &out) {
    const Rgb first{expand(field(word, 60, 2) << 2 | field(word, 57, 2), 4),
                    expand(field(word, 55, 4), 4),
                    expand(field(word, 51, 4), 4)};
    const Rgb second{expand(field(word, 47, 4), 4),
                     expand(field(word, 43, 4), 4),
                     expand(field(word, 39, 4), 4)};
    const auto distance = kDistances[field(word, 35, 2) << 1 | field(word, 32, 1)];
    storePaintColors(word,
                     {first, offset(second, distance), second, offset(second, -distance)},
                     transparentAllowed,
                     out);
}

void decodeHMode(std::uint64_t word, bool transparentAllowed, TexelBlock &out) {
    const std::array<unsigned, 3> first{field(word, 62, 4),
                                        field(word, 58, 3) << 1 | field(word, 52, 1),
                                        field(word, 51, 1) << 3 | field(word, 49, 3)};
    const std::array<unsigned, 3> second{
        field(word, 46, 4), field(word, 42, 4), field(word, 38, 4)};
    // The order of the base colours provides the least significant bit of the distance index.
    const auto firstValue = first[0] << 8 | first[1] << 4 | first[2];
    const auto secondValue = second[0] << 8 | second[1] << 4 | second[2];
    const auto distance = kDistances[field(word, 34, 1) << 2 | field(word, 32, 1) << 1 |
                                     (firstValue >= secondValue ? 1U : 0U)];
    const Rgb firstColor{expand(first[0], 4), expand(first[1], 4), expand(first[2], 4)};
    const Rgb secondColor{expand(second[0], 4), expand(second[1], 4), expand(second[2], 4)};
    storePaintColors(word,
                     {offset(firstColor, distance),
                      offset(firstColor, -distance),
                      offset(secondColor, distance),
                      offset(secondColor, -distance)},
                     transparentAllowed,
                     out);
}

void decodePlanarMode(std::uint64_t word, TexelBlock &out) {
    const Rgb origin{expand(field(word, 62, 6), 6),
                     expand(field(word, 56, 1) << 6 | field(word, 54, 6), 7),
                     expand(field(word, 48, 1) << 5 | field(word, 44, 2) << 3 |
                                field(word, 41, 2) << 1 | field(word, 39, 1),
                            6)};
    const Rgb horizontal{expand(field(word, 38, 5) << 1 | field(word, 32, 1), 6),
                         expand(field(word, 31, 7), 7),
                         expand(field(word, 24, 6), 6)};
    const Rgb vertical{
        expand(field(word, 18, 6), 6), expand(field(word, 12, 7), 7), expand(field(word, 5, 6), 6)};
    for (unsigned y = 0; y < kBlockSide; ++y) {
        for (unsigned x = 0; x < kBlockSide; ++x) {
            Rgb color;
            for (unsigned c = 0; c < 3; ++c) {
                const auto ix = static_cast<int>(x);
                const auto iy = static_cast<int>(y);
                color[c] = (ix * (horizontal[c] - origin[c]) + iy * (vertical[c] - origin[c]) +
                            4 * origin[c] + 2) >>
                           2;
            }
            store(out, x, y, color, kOpaque);
        }
    }
}

int signExtend3(unsigned value) {
    return value >= 4 ? static_cast<int>(value) - 8 : static_cast<int>(value);
}

// The colour half of an ETC2 RGB or punch-through block. In punch-through blocks, bit 33 is the
// opaque bit and every block uses the differential mode or one of the ETC2 modes.
void decodeColor(Bytes block, bool punchThrough, TexelBlock &out) {
    const auto word = loadBigEndian(block);
    const bool bit33 = field(word, 33, 1) != 0;
    const bool differential = punchThrough || bit33;
    const bool transparentAllowed = punchThrough && !bit33;
    std::array<Rgb, 2> base;
    if (differential) {
        const std::array<unsigned, 3> first{
            field(word, 63, 5), field(word, 55, 5), field(word, 47, 5)};
        std::array<int, 3> second;
        for (unsigned c = 0; c < 3; ++c) {
            second[c] = static_cast<int>(first[c]) + signExtend3(field(word, 58 - 8 * c, 3));
        }
        // A colour outside the 5-bit range selects the T, H, or planar mode (section 22).
        if (second[0] < 0 || second[0] > kDifferentialMax) {
            decodeTMode(word, transparentAllowed, out);
            return;
        }
        if (second[1] < 0 || second[1] > kDifferentialMax) {
            decodeHMode(word, transparentAllowed, out);
            return;
        }
        if (second[2] < 0 || second[2] > kDifferentialMax) {
            decodePlanarMode(word, out);
            return;
        }
        for (unsigned c = 0; c < 3; ++c) {
            base[0][c] = expand(first[c], 5);
            base[1][c] = expand(static_cast<unsigned>(second[c]), 5);
        }
    } else {
        for (unsigned c = 0; c < 3; ++c) {
            base[0][c] = expand(field(word, 63 - 8 * c, 4), 4);
            base[1][c] = expand(field(word, 59 - 8 * c, 4), 4);
        }
    }
    const std::array<unsigned, 2> tables{field(word, 39, 3), field(word, 36, 3)};
    const bool flip = field(word, 32, 1) != 0;
    for (unsigned y = 0; y < kBlockSide; ++y) {
        for (unsigned x = 0; x < kBlockSide; ++x) {
            const unsigned subblock = flip ? (y >= 2 ? 1 : 0) : (x >= 2 ? 1 : 0);
            const auto index = pixelIndex(word, x, y);
            const auto &modifiers = kIntensityModifiers[tables[subblock]];
            int modifier = (index & 1) != 0 ? modifiers[1] : modifiers[0];
            if ((index & 2) != 0) {
                modifier = -modifier;
            }
            // Without the opaque bit, the small modifiers are zero and index 2 is transparent.
            if (transparentAllowed && (index & 1) == 0) {
                modifier = 0;
            }
            store(out,
                  x,
                  y,
                  offset(base[subblock], modifier),
                  transparentAllowed && index == 2 ? 0 : kOpaque);
        }
    }
}

std::uint64_t eacIndices(Bytes block) {
    std::uint64_t bits = 0;
    for (std::size_t i = 2; i < kBlockSize; ++i) {
        bits = (bits << 8) | block[i];
    }
    return bits;
}

unsigned eacIndex(std::uint64_t indices, unsigned x, unsigned y) {
    const auto texel = x * kBlockSide + y;
    return static_cast<unsigned>((indices >> (kEacIndexTop - kIndexBitsPerTexel * texel)) & 7);
}

// An 8-bit EAC block, the alpha of ETC2 RGBA.
void decodeAlpha(Bytes block, TexelBlock &out) {
    const int base = block[0];
    const int multiplier = block[1] >> 4;
    const auto &modifiers = kEacModifiers[block[1] & 0xF];
    const auto indices = eacIndices(block);
    for (unsigned y = 0; y < kBlockSide; ++y) {
        for (unsigned x = 0; x < kBlockSide; ++x) {
            out[(y * kBlockSide + x) * kChannelCount + kAlphaChannel] =
                clampByte(base + modifiers[eacIndex(indices, x, y)] * multiplier);
        }
    }
}

// An 11-bit EAC block, scaled to 8 bits and written to @p channel.
void decodeEleven(Bytes block, bool isSigned, unsigned channel, TexelBlock &out) {
    const int multiplier = block[1] >> 4;
    const auto &modifiers = kEacModifiers[block[1] & 0xF];
    const auto indices = eacIndices(block);
    int base;
    if (isSigned) {
        base = std::max(static_cast<int>(static_cast<std::int8_t>(block[0])), -127);
    } else {
        base = block[0];
    }
    for (unsigned y = 0; y < kBlockSide; ++y) {
        for (unsigned x = 0; x < kBlockSide; ++x) {
            const auto modifier = modifiers[eacIndex(indices, x, y)];
            // A multiplier of zero scales the modifier by one eighth.
            const auto step = multiplier == 0 ? modifier : modifier * multiplier * kEac11Scale;
            std::uint8_t value;
            if (isSigned) {
                const auto eleven =
                    std::clamp(base * kEac11Scale + step, -kEac11SignedMax, kEac11SignedMax);
                value = static_cast<std::uint8_t>(
                    ((eleven + kEac11SignedMax) * kMaxByte + kEac11SignedMax) /
                    (2 * kEac11SignedMax));
            } else {
                const auto eleven =
                    std::clamp(base * kEac11Scale + kEac11Bias + step, 0, kEac11Max);
                value = static_cast<std::uint8_t>((eleven * kMaxByte + kEac11Max / 2) / kEac11Max);
            }
            out[(y * kBlockSide + x) * kChannelCount + channel] = value;
        }
    }
}

void fillChannel(TexelBlock &out, unsigned channel, std::uint8_t value) {
    for (std::size_t i = 0; i < kTexelsPerBlock; ++i) {
        out[i * kChannelCount + channel] = value;
    }
}

} // namespace

void decodeEtcBlock(Bytes block, BlockFormat format, TexelBlock &out) {
    switch (format) {
    case BlockFormat::Etc2Rgb:
        decodeColor(block, false, out);
        break;
    case BlockFormat::Etc2RgbA1:
        decodeColor(block, true, out);
        break;
    case BlockFormat::Etc2Rgba:
        decodeColor(block.subspan(kBlockSize, kBlockSize), false, out);
        decodeAlpha(block, out);
        break;
    case BlockFormat::EacR11:
    case BlockFormat::EacR11Signed:
        decodeEleven(block, format == BlockFormat::EacR11Signed, 0, out);
        for (std::size_t i = 0; i < kTexelsPerBlock; ++i) {
            out[i * kChannelCount + 1] = out[i * kChannelCount];
            out[i * kChannelCount + 2] = out[i * kChannelCount];
        }
        fillChannel(out, kAlphaChannel, kOpaque);
        break;
    case BlockFormat::EacRg11:
    case BlockFormat::EacRg11Signed:
        decodeEleven(block, format == BlockFormat::EacRg11Signed, 0, out);
        decodeEleven(
            block.subspan(kBlockSize, kBlockSize), format == BlockFormat::EacRg11Signed, 1, out);
        fillChannel(out, 2, 0);
        fillChannel(out, kAlphaChannel, kOpaque);
        break;
    default:
        break;
    }
}

} // namespace Pvr::Detail
