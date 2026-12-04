#include <algorithm>
#include <array>
#include <bit>
#include <span>

#include "internal.h"

// BC6H and BC7 (BPTC) follow section 20 of the Khronos Data Format Specification 1.3. The
// partition, anchor, and BC6H layout tables were generated from Tables 114 to 118 and 122 of that
// specification, and the BC6H layouts were checked against Tables 123 and 124.

namespace Pvr::Detail {

namespace {

constexpr unsigned kChannelCount = 4;
constexpr unsigned kAlphaChannel = 3;
constexpr std::uint8_t kOpaque = 255;
constexpr std::size_t kPartitionCount = 64;
constexpr unsigned kMaxSubsets = 3;
constexpr unsigned kWeightBits = 6;
constexpr int kWeightTotal = 1 << kWeightBits;
constexpr int kWeightRounding = kWeightTotal / 2;

// Interpolation weights by index precision (Table 119).
constexpr std::array<std::uint8_t, 4> kWeights2 = {0, 21, 43, 64};
constexpr std::array<std::uint8_t, 8> kWeights3 = {0, 9, 18, 27, 37, 46, 55, 64};
constexpr std::array<std::uint8_t, 16> kWeights4 = {
    0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};

// Bit x + 4y is the subset of texel (x, y) in a two-subset partition (Table 114).
constexpr std::array<std::uint16_t, kPartitionCount> kPartitions2 = {
    0xCCCC, 0x8888, 0xEEEE, 0xECC8, 0xC880, 0xFEEC, 0xFEC8, 0xEC80, 0xC800, 0xFFEC, 0xFE80,
    0xE800, 0xFFE8, 0xFF00, 0xFFF0, 0xF000, 0xF710, 0x008E, 0x7100, 0x08CE, 0x008C, 0x7310,
    0x3100, 0x8CCE, 0x088C, 0x3110, 0x6666, 0x366C, 0x17E8, 0x0FF0, 0x718E, 0x399C, 0xAAAA,
    0xF0F0, 0x5A5A, 0x33CC, 0x3C3C, 0x55AA, 0x9696, 0xA55A, 0x73CE, 0x13C8, 0x324C, 0x3BDC,
    0x6996, 0xC33C, 0x9966, 0x0660, 0x0272, 0x04E4, 0x4E40, 0x2720, 0xC936, 0x936C, 0x39C6,
    0x639C, 0x9336, 0x9CC6, 0x817E, 0xE718, 0xCCF0, 0x0FCC, 0x7744, 0xEE22};

// Bits 2(x + 4y) and 2(x + 4y) + 1 are the subset of texel (x, y) in a three-subset partition
// (Table 115).
constexpr std::array<std::uint32_t, kPartitionCount> kPartitions3 = {
    0xAA685050, 0x6A5A5040, 0x5A5A4200, 0x5450A0A8, 0xA5A50000, 0xA0A05050, 0x5555A0A0, 0x5A5A5050,
    0xAA550000, 0xAA555500, 0xAAAA5500, 0x90909090, 0x94949494, 0xA4A4A4A4, 0xA9A59450, 0x2A0A4250,
    0xA5945040, 0x0A425054, 0xA5A5A500, 0x55A0A0A0, 0xA8A85454, 0x6A6A4040, 0xA4A45000, 0x1A1A0500,
    0x0050A4A4, 0xAAA59090, 0x14696914, 0x69691400, 0xA08585A0, 0xAA821414, 0x50A4A450, 0x6A5A0200,
    0xA9A58000, 0x5090A0A8, 0xA8A09050, 0x24242424, 0x00AA5500, 0x24924924, 0x24499224, 0x50A50A50,
    0x500AA550, 0xAAAA4444, 0x66660000, 0xA5A0A5A0, 0x50A050A0, 0x69286928, 0x44AAAA44, 0x66666600,
    0xAA444444, 0x54A854A8, 0x95809580, 0x96969600, 0xA85454A8, 0x80959580, 0xAA141414, 0x96960000,
    0xAAAA1414, 0xA05050A0, 0xA0A5A5A0, 0x96000000, 0x40804080, 0xA9A8A9A8, 0xAAAAAA44, 0x2A4A5254};

// Anchor texels of the second subset of two-subset partitions (Table 118), and of the second and
// third subsets of three-subset partitions (Tables 116 and 117).
constexpr std::array<std::uint8_t, kPartitionCount> kAnchors2 = {
    15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 2,  8, 2, 2, 8,
    8,  15, 2,  8,  2,  2,  8,  8,  2,  2,  15, 15, 6,  8,  2,  8,  15, 15, 2, 8, 2, 2,
    2,  15, 15, 6,  6,  2,  6,  8,  15, 15, 2,  2,  15, 15, 15, 15, 15, 2,  2, 15};
constexpr std::array<std::uint8_t, kPartitionCount> kAnchors3Second = {
    3,  3,  15, 15, 8, 3,  15, 15, 8,  8,  6, 6,  6, 5,  3, 3,  3,  3,  8,  15, 3,  3,
    6,  10, 5,  8,  8, 6,  8,  5,  15, 15, 8, 15, 3, 5,  6, 10, 8,  15, 15, 3,  15, 5,
    15, 15, 15, 15, 3, 15, 5,  5,  5,  8,  5, 10, 5, 10, 8, 13, 15, 12, 3,  3};
constexpr std::array<std::uint8_t, kPartitionCount> kAnchors3Third = {
    15, 8, 8, 3,  15, 15, 3,  8,  15, 15, 15, 15, 15, 15, 15, 8,  15, 8,  15, 3,  15, 8,
    15, 8, 3, 15, 6,  10, 15, 15, 10, 8,  15, 3,  15, 10, 10, 8,  9,  10, 6,  15, 8,  15,
    3,  6, 6, 8,  15, 3,  15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 3,  15, 15, 8};

// Reads a block from its least significant bit up.
class BitReader {
public:
    explicit BitReader(Bytes block, unsigned position = 0) : block_(block), position_(position) {
    }

    unsigned read(unsigned count) {
        unsigned value = 0;
        for (unsigned i = 0; i < count; ++i) {
            value |= static_cast<unsigned>((block_[position_ / 8] >> (position_ % 8)) & 1) << i;
            ++position_;
        }
        return value;
    }

private:
    Bytes block_;
    unsigned position_;
};

int interpolate(int first, int second, unsigned weight) {
    const auto w = static_cast<int>(weight);
    return ((kWeightTotal - w) * first + w * second + kWeightRounding) >> kWeightBits;
}

unsigned weightOf(unsigned index, unsigned bits) {
    switch (bits) {
    case 2:
        return kWeights2[index];
    case 3:
        return kWeights3[index];
    default:
        return kWeights4[index];
    }
}

// BC7.

struct Bc7Mode {
    unsigned subsets;
    unsigned partitionBits;
    unsigned rotationBits;
    unsigned indexSelectionBits;
    unsigned colorBits;
    unsigned alphaBits;
    bool endpointPBits;
    bool sharedPBits;
    unsigned indexBits;
    unsigned secondaryIndexBits;
};

// Mode parameters (Table 109).
constexpr std::array<Bc7Mode, 8> kBc7Modes = {{
    {3, 4, 0, 0, 4, 0, true, false, 3, 0},
    {2, 6, 0, 0, 6, 0, false, true, 3, 0},
    {3, 6, 0, 0, 5, 0, false, false, 2, 0},
    {2, 6, 0, 0, 7, 0, true, false, 2, 0},
    {1, 0, 2, 1, 5, 6, false, false, 2, 3},
    {1, 0, 2, 0, 7, 8, false, false, 2, 2},
    {1, 0, 0, 0, 7, 7, true, false, 4, 0},
    {2, 6, 0, 0, 5, 5, true, false, 2, 0},
}};

unsigned bc7Subset(const Bc7Mode &mode, unsigned partition, unsigned texel) {
    switch (mode.subsets) {
    case 2:
        return (kPartitions2[partition] >> texel) & 1;
    case 3:
        return (kPartitions3[partition] >> (2 * texel)) & 3;
    default:
        return 0;
    }
}

bool isAnchor(unsigned subsets, unsigned partition, unsigned texel) {
    if (texel == 0) {
        return true;
    }
    if (subsets == 2) {
        return texel == kAnchors2[partition];
    }
    if (subsets == 3) {
        return texel == kAnchors3Second[partition] || texel == kAnchors3Third[partition];
    }
    return false;
}

std::uint8_t expandEndpoint(unsigned value, unsigned precision) {
    const auto shifted = value << (8 - precision);
    return static_cast<std::uint8_t>(shifted | (shifted >> precision));
}

// BC6H.

enum Field : unsigned { R0, G0, B0, R1, G1, B1, R2, G2, B2, R3, G3, B3, PartitionField };

constexpr unsigned kFieldCount = PartitionField + 1;
constexpr unsigned kFieldShift = 4;
constexpr unsigned kFieldBitMask = 0xF;

// One byte per block bit after the mode bits: the field number times 16 plus the bit of the field
// the block bit sets.
constexpr std::array<std::uint8_t, 80> kLayout0 = {
    116, 132, 180, 0,  1,  2,  3,  4,   5,   6,   7,   8,   9,   16,  17,  18,  19,  20,  21,  22,
    23,  24,  25,  32, 33, 34, 35, 36,  37,  38,  39,  40,  41,  48,  49,  50,  51,  52,  164, 112,
    113, 114, 115, 64, 65, 66, 67, 68,  176, 160, 161, 162, 163, 80,  81,  82,  83,  84,  177, 128,
    129, 130, 131, 96, 97, 98, 99, 100, 178, 144, 145, 146, 147, 148, 179, 192, 193, 194, 195, 196};
constexpr std::array<std::uint8_t, 80> kLayout1 = {
    117, 164, 165, 0,  1,  2,  3,  4,   5,   6,   176, 177, 132, 16,  17,  18,  19,  20,  21,  22,
    133, 178, 116, 32, 33, 34, 35, 36,  37,  38,  179, 181, 180, 48,  49,  50,  51,  52,  53,  112,
    113, 114, 115, 64, 65, 66, 67, 68,  69,  160, 161, 162, 163, 80,  81,  82,  83,  84,  85,  128,
    129, 130, 131, 96, 97, 98, 99, 100, 101, 144, 145, 146, 147, 148, 149, 192, 193, 194, 195, 196};
constexpr std::array<std::uint8_t, 77> kLayout2 = {
    0,  1,  2,  3,  4,   5,   6,   7,   8,   9,   16,  17,  18,  19,  20,  21,  22,  23,  24,  25,
    32, 33, 34, 35, 36,  37,  38,  39,  40,  41,  48,  49,  50,  51,  52,  10,  112, 113, 114, 115,
    64, 65, 66, 67, 26,  176, 160, 161, 162, 163, 80,  81,  82,  83,  42,  177, 128, 129, 130, 131,
    96, 97, 98, 99, 100, 178, 144, 145, 146, 147, 148, 179, 192, 193, 194, 195, 196};
constexpr std::array<std::uint8_t, 77> kLayout6 = {
    0,  1,  2,  3,  4,   5,   6,   7,   8,   9,   16,  17,  18,  19,  20,  21,  22,  23,  24,  25,
    32, 33, 34, 35, 36,  37,  38,  39,  40,  41,  48,  49,  50,  51,  10,  164, 112, 113, 114, 115,
    64, 65, 66, 67, 68,  26,  160, 161, 162, 163, 80,  81,  82,  83,  42,  177, 128, 129, 130, 131,
    96, 97, 98, 99, 176, 178, 144, 145, 146, 147, 116, 179, 192, 193, 194, 195, 196};
constexpr std::array<std::uint8_t, 77> kLayout10 = {
    0,  1,  2,  3,  4,   5,   6,   7,   8,   9,   16,  17,  18,  19,  20,  21,  22,  23,  24,  25,
    32, 33, 34, 35, 36,  37,  38,  39,  40,  41,  48,  49,  50,  51,  10,  132, 112, 113, 114, 115,
    64, 65, 66, 67, 26,  176, 160, 161, 162, 163, 80,  81,  82,  83,  84,  42,  128, 129, 130, 131,
    96, 97, 98, 99, 177, 178, 144, 145, 146, 147, 180, 179, 192, 193, 194, 195, 196};
constexpr std::array<std::uint8_t, 77> kLayout14 = {
    0,  1,  2,  3,  4,   5,   6,   7,   8,   132, 16,  17,  18,  19,  20,  21,  22,  23,  24,  116,
    32, 33, 34, 35, 36,  37,  38,  39,  40,  180, 48,  49,  50,  51,  52,  164, 112, 113, 114, 115,
    64, 65, 66, 67, 68,  176, 160, 161, 162, 163, 80,  81,  82,  83,  84,  177, 128, 129, 130, 131,
    96, 97, 98, 99, 100, 178, 144, 145, 146, 147, 148, 179, 192, 193, 194, 195, 196};
constexpr std::array<std::uint8_t, 77> kLayout18 = {
    0,  1,  2,  3,  4,   5,   6,   7,   164, 132, 16,  17,  18,  19,  20,  21,  22,  23,  178, 116,
    32, 33, 34, 35, 36,  37,  38,  39,  179, 180, 48,  49,  50,  51,  52,  53,  112, 113, 114, 115,
    64, 65, 66, 67, 68,  176, 160, 161, 162, 163, 80,  81,  82,  83,  84,  177, 128, 129, 130, 131,
    96, 97, 98, 99, 100, 101, 144, 145, 146, 147, 148, 149, 192, 193, 194, 195, 196};
constexpr std::array<std::uint8_t, 77> kLayout22 = {
    0,  1,  2,  3,  4,   5,   6,   7,   176, 132, 16,  17,  18,  19,  20,  21,  22,  23,  117, 116,
    32, 33, 34, 35, 36,  37,  38,  39,  165, 180, 48,  49,  50,  51,  52,  164, 112, 113, 114, 115,
    64, 65, 66, 67, 68,  69,  160, 161, 162, 163, 80,  81,  82,  83,  84,  177, 128, 129, 130, 131,
    96, 97, 98, 99, 100, 178, 144, 145, 146, 147, 148, 179, 192, 193, 194, 195, 196};
constexpr std::array<std::uint8_t, 77> kLayout26 = {
    0,  1,  2,  3,  4,   5,   6,   7,   177, 132, 16,  17,  18,  19,  20,  21,  22,  23,  133, 116,
    32, 33, 34, 35, 36,  37,  38,  39,  181, 180, 48,  49,  50,  51,  52,  164, 112, 113, 114, 115,
    64, 65, 66, 67, 68,  176, 160, 161, 162, 163, 80,  81,  82,  83,  84,  85,  128, 129, 130, 131,
    96, 97, 98, 99, 100, 178, 144, 145, 146, 147, 148, 179, 192, 193, 194, 195, 196};
constexpr std::array<std::uint8_t, 77> kLayout30 = {
    0,  1,  2,  3,  4,   5,   164, 176, 177, 132, 16,  17,  18,  19,  20,  21,  117, 133, 178, 116,
    32, 33, 34, 35, 36,  37,  165, 179, 181, 180, 48,  49,  50,  51,  52,  53,  112, 113, 114, 115,
    64, 65, 66, 67, 68,  69,  160, 161, 162, 163, 80,  81,  82,  83,  84,  85,  128, 129, 130, 131,
    96, 97, 98, 99, 100, 101, 144, 145, 146, 147, 148, 149, 192, 193, 194, 195, 196};
constexpr std::array<std::uint8_t, 60> kLayout3 = {
    0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  16, 17, 18, 19, 20, 21, 22, 23, 24, 25,
    32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57,
    64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89};
constexpr std::array<std::uint8_t, 60> kLayout7 = {
    0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  16, 17, 18, 19, 20, 21, 22, 23, 24, 25,
    32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 48, 49, 50, 51, 52, 53, 54, 55, 56, 10,
    64, 65, 66, 67, 68, 69, 70, 71, 72, 26, 80, 81, 82, 83, 84, 85, 86, 87, 88, 42};
constexpr std::array<std::uint8_t, 60> kLayout11 = {
    0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  16, 17, 18, 19, 20, 21, 22, 23, 24, 25,
    32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 48, 49, 50, 51, 52, 53, 54, 55, 11, 10,
    64, 65, 66, 67, 68, 69, 70, 71, 27, 26, 80, 81, 82, 83, 84, 85, 86, 87, 43, 42};
constexpr std::array<std::uint8_t, 60> kLayout15 = {
    0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  16, 17, 18, 19, 20, 21, 22, 23, 24, 25,
    32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 48, 49, 50, 51, 15, 14, 13, 12, 11, 10,
    64, 65, 66, 67, 31, 30, 29, 28, 27, 26, 80, 81, 82, 83, 47, 46, 45, 44, 43, 42};

struct Bc6hMode {
    unsigned number;
    bool transformed;
    unsigned endpointBits;
    std::array<unsigned, 3> deltaBits;
    std::span<const std::uint8_t> layout;
};

// Mode parameters (Table 121). Modes without transformed endpoints store every endpoint with the
// full precision.
constexpr std::array<Bc6hMode, 14> kBc6hModes = {{
    {0, true, 10, {5, 5, 5}, kLayout0},
    {1, true, 7, {6, 6, 6}, kLayout1},
    {2, true, 11, {5, 4, 4}, kLayout2},
    {6, true, 11, {4, 5, 4}, kLayout6},
    {10, true, 11, {4, 4, 5}, kLayout10},
    {14, true, 9, {5, 5, 5}, kLayout14},
    {18, true, 8, {6, 5, 5}, kLayout18},
    {22, true, 8, {5, 6, 5}, kLayout22},
    {26, true, 8, {5, 5, 6}, kLayout26},
    {30, false, 6, {6, 6, 6}, kLayout30},
    {3, false, 10, {10, 10, 10}, kLayout3},
    {7, true, 11, {9, 9, 9}, kLayout7},
    {11, true, 12, {8, 8, 8}, kLayout11},
    {15, true, 16, {4, 4, 4}, kLayout15},
}};

constexpr unsigned kShortModeBits = 2;
constexpr unsigned kLongModeBits = 5;
constexpr unsigned kTwoSubsetIndexBits = 3;
constexpr unsigned kOneSubsetIndexBits = 4;
constexpr unsigned kTwoSubsetIndexStart = 82;
constexpr unsigned kOneSubsetIndexStart = 65;
constexpr int kHalfMaximum = 0x7FFF;
constexpr int kUnsignedHalfMaximum = 0xFFFF;
constexpr unsigned kSignBit = 0x8000;

int signExtend(int value, unsigned bits) {
    const auto sign = 1 << (bits - 1);
    return (value & (sign - 1)) - (value & sign);
}

// Unquantise an endpoint component to 16 bits (section 20).
int unquantize(int value, unsigned bits, bool isSigned) {
    constexpr unsigned kFullBits = 15;
    constexpr int kHalfStep = 0x4000;
    if (!isSigned) {
        if (bits >= kFullBits) {
            return value;
        }
        if (value == 0) {
            return 0;
        }
        if (value == (1 << bits) - 1) {
            return kUnsignedHalfMaximum;
        }
        return ((value << kFullBits) + kHalfStep) >> (bits - 1);
    }
    if (bits >= kFullBits + 1) {
        return value;
    }
    const bool negative = value < 0;
    const auto magnitude = negative ? -value : value;
    int result;
    if (magnitude == 0) {
        result = 0;
    } else if (magnitude >= (1 << (bits - 1)) - 1) {
        result = kHalfMaximum;
    } else {
        result = ((magnitude << kFullBits) + kHalfStep) >> (bits - 1);
    }
    return negative ? -result : result;
}

// Map an interpolated value to the bits of a half float (section 20).
std::uint16_t finishUnquantize(int value, bool isSigned) {
    constexpr int kUnsignedScale = 31;
    constexpr unsigned kUnsignedShift = 6;
    constexpr unsigned kSignedShift = 5;
    if (!isSigned) {
        return static_cast<std::uint16_t>((value * kUnsignedScale) >> kUnsignedShift);
    }
    if (value < 0) {
        return static_cast<std::uint16_t>((((-value) * kUnsignedScale) >> kSignedShift) | kSignBit);
    }
    return static_cast<std::uint16_t>((value * kUnsignedScale) >> kSignedShift);
}

const Bc6hMode *findBc6hMode(Bytes block) {
    const unsigned shortMode = block[0] & 0x3;
    const unsigned number = shortMode < 2 ? shortMode : block[0] & 0x1F;
    const auto mode = std::ranges::find_if(
        kBc6hModes, [number](const Bc6hMode &candidate) { return candidate.number == number; });
    return mode == kBc6hModes.end() ? nullptr : &*mode;
}

} // namespace

void decodeBc7Block(Bytes block, TexelBlock &out) {
    if (block[0] == 0) {
        out.fill(0);
        return;
    }
    const auto modeNumber = static_cast<unsigned>(std::countr_zero(block[0]));
    const auto &mode = kBc7Modes[modeNumber];
    BitReader reader(block, modeNumber + 1);
    const auto partition = reader.read(mode.partitionBits);
    const auto rotation = reader.read(mode.rotationBits);
    const auto indexSelection = reader.read(mode.indexSelectionBits);

    const auto endpointCount = 2 * mode.subsets;
    std::array<std::array<unsigned, kChannelCount>, 2 * kMaxSubsets> endpoints{};
    for (unsigned c = 0; c < 3; ++c) {
        for (unsigned e = 0; e < endpointCount; ++e) {
            endpoints[e][c] = reader.read(mode.colorBits);
        }
    }
    for (unsigned e = 0; e < endpointCount && mode.alphaBits > 0; ++e) {
        endpoints[e][kAlphaChannel] = reader.read(mode.alphaBits);
    }
    const unsigned channels = mode.alphaBits > 0 ? kChannelCount : 3;
    if (mode.endpointPBits) {
        for (unsigned e = 0; e < endpointCount; ++e) {
            const auto bit = reader.read(1);
            for (unsigned c = 0; c < channels; ++c) {
                endpoints[e][c] = (endpoints[e][c] << 1) | bit;
            }
        }
    }
    if (mode.sharedPBits) {
        for (unsigned s = 0; s < mode.subsets; ++s) {
            const auto bit = reader.read(1);
            for (unsigned e = 2 * s; e < 2 * s + 2; ++e) {
                for (unsigned c = 0; c < channels; ++c) {
                    endpoints[e][c] = (endpoints[e][c] << 1) | bit;
                }
            }
        }
    }
    const bool hasPBits = mode.endpointPBits || mode.sharedPBits;
    const auto colorPrecision = mode.colorBits + (hasPBits ? 1 : 0);
    const auto alphaPrecision = mode.alphaBits + (mode.endpointPBits ? 1 : 0);
    std::array<std::array<std::uint8_t, kChannelCount>, 2 * kMaxSubsets> colors{};
    for (unsigned e = 0; e < endpointCount; ++e) {
        for (unsigned c = 0; c < 3; ++c) {
            colors[e][c] = expandEndpoint(endpoints[e][c], colorPrecision);
        }
        colors[e][kAlphaChannel] = mode.alphaBits > 0 ?
                                       expandEndpoint(endpoints[e][kAlphaChannel], alphaPrecision) :
                                       kOpaque;
    }

    std::array<unsigned, kTexelsPerBlock> primary{};
    for (unsigned i = 0; i < kTexelsPerBlock; ++i) {
        primary[i] = reader.read(mode.indexBits - (isAnchor(mode.subsets, partition, i) ? 1 : 0));
    }
    std::array<unsigned, kTexelsPerBlock> secondary{};
    for (unsigned i = 0; i < kTexelsPerBlock && mode.secondaryIndexBits > 0; ++i) {
        secondary[i] = reader.read(mode.secondaryIndexBits - (i == 0 ? 1 : 0));
    }

    // Mode 4 can swap which index set the colour and the alpha use.
    const bool swapIndices = indexSelection != 0;
    for (unsigned i = 0; i < kTexelsPerBlock; ++i) {
        const auto subset = bc7Subset(mode, partition, i);
        const auto &first = colors[2 * subset];
        const auto &second = colors[2 * subset + 1];
        unsigned colorIndex = primary[i];
        unsigned colorBits = mode.indexBits;
        unsigned alphaIndex = primary[i];
        unsigned alphaBits = mode.indexBits;
        if (mode.secondaryIndexBits > 0) {
            alphaIndex = secondary[i];
            alphaBits = mode.secondaryIndexBits;
            if (swapIndices) {
                std::swap(colorIndex, alphaIndex);
                std::swap(colorBits, alphaBits);
            }
        }
        auto *texel = out.data() + i * kChannelCount;
        for (unsigned c = 0; c < 3; ++c) {
            texel[c] = static_cast<std::uint8_t>(
                interpolate(first[c], second[c], weightOf(colorIndex, colorBits)));
        }
        texel[kAlphaChannel] = static_cast<std::uint8_t>(interpolate(
            first[kAlphaChannel], second[kAlphaChannel], weightOf(alphaIndex, alphaBits)));
        // Rotation 1, 2, and 3 swap alpha with red, green, and blue.
        if (rotation != 0) {
            std::swap(texel[rotation - 1], texel[kAlphaChannel]);
        }
    }
}

void decodeBc6hBlock(Bytes block, bool isSigned, TexelBlock &out) {
    const auto *mode = findBc6hMode(block);
    if (mode == nullptr) {
        for (unsigned i = 0; i < kTexelsPerBlock; ++i) {
            std::fill_n(out.data() + i * kChannelCount, 3, std::uint8_t{0});
            out[i * kChannelCount + kAlphaChannel] = kOpaque;
        }
        return;
    }
    const bool twoSubsets = mode->layout.size() != kLayout3.size();
    BitReader reader(block, (mode->number < 2) ? kShortModeBits : kLongModeBits);
    std::array<int, kFieldCount> fields{};
    for (const auto code : mode->layout) {
        fields[code >> kFieldShift] |= static_cast<int>(reader.read(1) << (code & kFieldBitMask));
    }

    const unsigned endpointCount = twoSubsets ? 4 : 2;
    std::array<std::array<int, 3>, 4> endpoints{};
    for (unsigned e = 0; e < endpointCount; ++e) {
        for (unsigned c = 0; c < 3; ++c) {
            endpoints[e][c] = fields[e * 3 + c];
        }
    }
    const auto bits = mode->endpointBits;
    const auto mask = static_cast<int>((1U << bits) - 1);
    for (unsigned c = 0; c < 3; ++c) {
        if (isSigned) {
            endpoints[0][c] = signExtend(endpoints[0][c], bits);
        }
        for (unsigned e = 1; e < endpointCount; ++e) {
            if (isSigned || mode->transformed) {
                endpoints[e][c] = signExtend(endpoints[e][c], mode->deltaBits[c]);
            }
            if (mode->transformed) {
                endpoints[e][c] = (endpoints[0][c] + endpoints[e][c]) & mask;
                if (isSigned) {
                    endpoints[e][c] = signExtend(endpoints[e][c], bits);
                }
            }
        }
    }
    for (unsigned e = 0; e < endpointCount; ++e) {
        for (unsigned c = 0; c < 3; ++c) {
            endpoints[e][c] = unquantize(endpoints[e][c], bits, isSigned);
        }
    }

    const auto partition = static_cast<unsigned>(fields[PartitionField]);
    const auto indexBits = twoSubsets ? kTwoSubsetIndexBits : kOneSubsetIndexBits;
    BitReader indices(block, twoSubsets ? kTwoSubsetIndexStart : kOneSubsetIndexStart);
    for (unsigned i = 0; i < kTexelsPerBlock; ++i) {
        const auto index =
            indices.read(indexBits - (isAnchor(twoSubsets ? 2 : 1, partition, i) ? 1 : 0));
        const unsigned subset = twoSubsets ? (kPartitions2[partition] >> i) & 1 : 0;
        const auto &first = endpoints[2 * subset];
        const auto &second = endpoints[2 * subset + 1];
        auto *texel = out.data() + i * kChannelCount;
        for (unsigned c = 0; c < 3; ++c) {
            const auto value = interpolate(first[c], second[c], weightOf(index, indexBits));
            texel[c] = halfToUnorm8(finishUnquantize(value, isSigned));
        }
        texel[kAlphaChannel] = kOpaque;
    }
}

} // namespace Pvr::Detail
