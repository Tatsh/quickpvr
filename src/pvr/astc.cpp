#include <algorithm>
#include <array>
#include <optional>
#include <utility>

#include "internal.h"

// ASTC follows section 23 of the Khronos Data Format Specification 1.3, decoded with the full
// (HDR) profile. LDR channels are reduced to the top 8 bits of the interpolated UNORM16 value
// (decode_unorm8). HDR channels are interpolated logarithmically, converted to half floats, and
// clamped to [0, 1]. Illegal blocks decode to the error colour, opaque magenta.

namespace Pvr::Detail {

namespace {

constexpr unsigned kChannelCount = 4;
constexpr unsigned kAlphaChannel = 3;
constexpr unsigned kMaxBlockSide = 12;
constexpr unsigned kMaxTexels = kMaxBlockSide * kMaxBlockSide;
constexpr unsigned kMaxWeights = 64;
constexpr unsigned kMaxPartitions = 4;
constexpr unsigned kMaxColorValues = 18;
constexpr unsigned kMinWeightBits = 24;
constexpr unsigned kMaxWeightBits = 96;
constexpr unsigned kBlockBits = 128;
constexpr std::size_t kBlockSize = 16;
constexpr int kMaxByte = 255;
constexpr int kMaxHdr = 0xFFF;
constexpr int kHdrOne = 0x780;
constexpr std::uint16_t kLargestFiniteHalf = 0x7BFF;
constexpr std::uint16_t kHalfInfinity = 0x7C00;
constexpr Color kErrorColor{255, 0, 255, 255};

using Texels = std::array<Color, kMaxTexels>;

// A 128-bit block, read from its least significant bit up.
class Bits {
public:
    explicit Bits(Bytes block) {
        for (std::size_t i = 0; i < kBlockSize; ++i) {
            bytes_[i] = block[i];
        }
    }

    // Bits outside [0, 128) read as zero.
    unsigned read(unsigned position, unsigned count) const {
        unsigned value = 0;
        for (unsigned i = 0; i < count; ++i) {
            const auto bit = position + i;
            if (bit < kBlockBits) {
                value |= static_cast<unsigned>((bytes_[bit / 8] >> (bit % 8)) & 1) << i;
            }
        }
        return value;
    }

    // The same block with bit n moved to bit 127 - n, for the weight stream.
    Bits reversed() const {
        Bits out = *this;
        for (std::size_t i = 0; i < kBlockSize; ++i) {
            out.bytes_[i] = reverseByte(bytes_[kBlockSize - 1 - i]);
        }
        return out;
    }

private:
    static std::uint8_t reverseByte(std::uint8_t value) {
        std::uint8_t out = 0;
        for (unsigned i = 0; i < 8; ++i) {
            out = static_cast<std::uint8_t>((out << 1) | ((value >> i) & 1));
        }
        return out;
    }

    std::array<std::uint8_t, kBlockSize> bytes_{};
};

// An integer sequence encoding range: values are trit or quint times 2^bits plus a bits-wide value.
struct Range {
    unsigned trits;
    unsigned quints;
    unsigned bits;
};

// Every range in ascending order (Table 154). Colour values may use any of them; weights use the
// first 12.
constexpr std::array<Range, 21> kRanges = {{
    {0, 0, 1}, {1, 0, 0}, {0, 0, 2}, {0, 1, 0}, {1, 0, 1}, {0, 0, 3}, {0, 1, 1},
    {1, 0, 2}, {0, 0, 4}, {0, 1, 2}, {1, 0, 3}, {0, 0, 5}, {0, 1, 3}, {1, 0, 4},
    {0, 0, 6}, {0, 1, 4}, {1, 0, 5}, {0, 0, 7}, {0, 1, 5}, {1, 0, 6}, {0, 0, 8},
}};

constexpr unsigned kMinColorRange = 4;

unsigned sequenceBits(unsigned count, const Range &range) {
    return count * range.bits + (count * 8 * range.trits + 4) / 5 +
           (count * 7 * range.quints + 2) / 3;
}

// Decode @p count values of @p range from @p start, reading at most @p length bits (Section 23.12).
void decodeSequence(const Bits &bits,
                    unsigned start,
                    unsigned length,
                    unsigned count,
                    const Range &range,
                    std::array<unsigned, kMaxWeights> &out) {
    const auto end = start + length;
    auto read = [&](unsigned position, unsigned width) {
        unsigned value = 0;
        for (unsigned i = 0; i < width; ++i) {
            if (position + i < end) {
                value |= bits.read(position + i, 1) << i;
            }
        }
        return value;
    };
    const auto n = range.bits;
    if (range.trits != 0) {
        for (unsigned block = 0; block * 5 < count; ++block) {
            auto position = start + block * (8 + 5 * n);
            std::array<unsigned, 5> low{};
            unsigned packed = 0;
            const std::array<unsigned, 5> packedWidths{2, 2, 1, 2, 1};
            unsigned packedPosition = 0;
            for (unsigned i = 0; i < 5; ++i) {
                low[i] = read(position, n);
                position += n;
                packed |= read(position, packedWidths[i]) << packedPosition;
                position += packedWidths[i];
                packedPosition += packedWidths[i];
            }
            const auto bit = [packed](unsigned index) { return (packed >> index) & 1; };
            std::array<unsigned, 5> trits{};
            unsigned c;
            if (((packed >> 2) & 7) == 7) {
                c = ((packed >> 5) & 7) << 2 | (packed & 3);
                trits[4] = 2;
                trits[3] = 2;
            } else {
                c = packed & 0x1F;
                if (((packed >> 5) & 3) == 3) {
                    trits[4] = 2;
                    trits[3] = bit(7);
                } else {
                    trits[4] = bit(7);
                    trits[3] = (packed >> 5) & 3;
                }
            }
            const auto cBit = [c](unsigned index) { return (c >> index) & 1; };
            if ((c & 3) == 3) {
                trits[2] = 2;
                trits[1] = cBit(4);
                trits[0] = cBit(3) << 1 | (cBit(2) & ~cBit(3) & 1);
            } else if (((c >> 2) & 3) == 3) {
                trits[2] = 2;
                trits[1] = 2;
                trits[0] = c & 3;
            } else {
                trits[2] = cBit(4);
                trits[1] = (c >> 2) & 3;
                trits[0] = cBit(1) << 1 | (cBit(0) & ~cBit(1) & 1);
            }
            for (unsigned i = 0; i < 5 && block * 5 + i < count; ++i) {
                out[block * 5 + i] = trits[i] << n | low[i];
            }
        }
        return;
    }
    if (range.quints != 0) {
        for (unsigned block = 0; block * 3 < count; ++block) {
            auto position = start + block * (7 + 3 * n);
            std::array<unsigned, 3> low{};
            unsigned packed = 0;
            const std::array<unsigned, 3> packedWidths{3, 2, 2};
            unsigned packedPosition = 0;
            for (unsigned i = 0; i < 3; ++i) {
                low[i] = read(position, n);
                position += n;
                packed |= read(position, packedWidths[i]) << packedPosition;
                position += packedWidths[i];
                packedPosition += packedWidths[i];
            }
            const auto bit = [packed](unsigned index) { return (packed >> index) & 1; };
            std::array<unsigned, 3> quints{};
            if (((packed >> 1) & 3) == 3 && ((packed >> 5) & 3) == 0) {
                quints[2] = bit(0) << 2 | (bit(4) & ~bit(0) & 1) << 1 | (bit(3) & ~bit(0) & 1);
                quints[1] = 4;
                quints[0] = 4;
            } else {
                unsigned c;
                if (((packed >> 1) & 3) == 3) {
                    quints[2] = 4;
                    c = ((packed >> 3) & 3) << 3 | (~(packed >> 5) & 3) << 1 | bit(0);
                } else {
                    quints[2] = (packed >> 5) & 3;
                    c = packed & 0x1F;
                }
                if ((c & 7) == 5) {
                    quints[1] = 4;
                    quints[0] = (c >> 3) & 3;
                } else {
                    quints[1] = (c >> 3) & 3;
                    quints[0] = c & 7;
                }
            }
            for (unsigned i = 0; i < 3 && block * 3 + i < count; ++i) {
                out[block * 3 + i] = quints[i] << n | low[i];
            }
        }
        return;
    }
    for (unsigned i = 0; i < count; ++i) {
        out[i] = read(start + i * n, n);
    }
}

// Unquantise a colour value to 0..255 (Table 158).
unsigned unquantizeColor(unsigned value, const Range &range) {
    if (range.trits == 0 && range.quints == 0) {
        return expandBits(value, range.bits);
    }
    const auto low = value & ((1U << range.bits) - 1);
    const auto digit = value >> range.bits;
    const unsigned a = (low & 1) != 0 ? 0x1FF : 0;
    const auto x = low >> 1;
    unsigned b = 0;
    unsigned c = 0;
    if (range.trits != 0) {
        switch (range.bits) {
        case 1:
            c = 204;
            break;
        case 2:
            b = x * 0x116;
            c = 93;
            break;
        case 3:
            b = x << 7 | x << 2 | x;
            c = 44;
            break;
        case 4:
            b = x << 6 | x;
            c = 22;
            break;
        case 5:
            b = x << 5 | x >> 2;
            c = 11;
            break;
        default:
            b = x << 4 | x >> 4;
            c = 5;
            break;
        }
    } else {
        switch (range.bits) {
        case 1:
            c = 113;
            break;
        case 2:
            b = x * 0x10C;
            c = 54;
            break;
        case 3:
            b = x << 7 | x << 2 | x >> 1;
            c = 26;
            break;
        case 4:
            b = x << 6 | x >> 1;
            c = 13;
            break;
        default:
            b = x << 5 | x >> 3;
            c = 6;
            break;
        }
    }
    auto result = digit * c + b;
    result ^= a;
    return (a & 0x80) | (result >> 2);
}

// Unquantise a weight to 0..64 (Tables 167 and 168).
unsigned unquantizeWeight(unsigned value, const Range &range) {
    constexpr std::array<unsigned, 3> kTritOnly{0, 32, 63};
    constexpr std::array<unsigned, 5> kQuintOnly{0, 16, 32, 47, 63};
    unsigned result;
    if (range.trits == 0 && range.quints == 0) {
        // The top 6 bits of an 8-bit replication equal a 6-bit replication.
        result = expandBits(value, range.bits) >> 2;
    } else if (range.bits == 0) {
        result = range.trits != 0 ? kTritOnly[value] : kQuintOnly[value];
    } else {
        const auto low = value & ((1U << range.bits) - 1);
        const auto digit = value >> range.bits;
        const unsigned a = (low & 1) != 0 ? 0x7F : 0;
        const auto x = low >> 1;
        unsigned b = 0;
        unsigned c = 0;
        if (range.trits != 0) {
            switch (range.bits) {
            case 1:
                c = 50;
                break;
            case 2:
                b = x * 0x45;
                c = 23;
                break;
            default:
                b = x << 5 | x;
                c = 11;
                break;
            }
        } else if (range.bits == 1) {
            c = 28;
        } else {
            b = x * 0x42;
            c = 13;
        }
        result = digit * c + b;
        result ^= a;
        result = (a & 0x20) | (result >> 2);
    }
    return result > 32 ? result + 1 : result;
}

struct Endpoint {
    std::array<int, kChannelCount> values{};
    std::array<bool, kChannelCount> hdr{};
};

struct EndpointPair {
    Endpoint first;
    Endpoint second;
    bool error{};
};

void setLdr(Endpoint &endpoint, int r, int g, int b, int a) {
    endpoint.values = {std::clamp(r, 0, kMaxByte),
                       std::clamp(g, 0, kMaxByte),
                       std::clamp(b, 0, kMaxByte),
                       std::clamp(a, 0, kMaxByte)};
    endpoint.hdr = {};
}

void setHdr(Endpoint &endpoint, int r, int g, int b, int a) {
    endpoint.values = {r, g, b, a};
    endpoint.hdr = {true, true, true, true};
}

void bitTransferSigned(int &a, int &b) {
    b >>= 1;
    b |= a & 0x80;
    a >>= 1;
    a &= 0x3F;
    if ((a & 0x20) != 0) {
        a -= 0x40;
    }
}

void blueContract(Endpoint &endpoint, int r, int g, int b, int a) {
    setLdr(endpoint, (r + b) >> 1, (g + b) >> 1, b, a);
}

int signExtend(int value, unsigned bits) {
    const auto sign = 1 << (bits - 1);
    return (value & (sign - 1)) - (value & sign);
}

// HDR endpoint mode 7 (Section 23.15.3).
void decodeHdrMode7(const unsigned *v, EndpointPair &pair) {
    const auto modeValue =
        static_cast<int>(((v[0] & 0xC0) >> 6) | ((v[1] & 0x80) >> 5) | ((v[2] & 0x80) >> 4));
    int majorComponent;
    int mode;
    if ((modeValue & 0xC) != 0xC) {
        majorComponent = modeValue >> 2;
        mode = modeValue & 3;
    } else if (modeValue != 0xF) {
        majorComponent = modeValue & 3;
        mode = 4;
    } else {
        majorComponent = 0;
        mode = 5;
    }
    auto red = static_cast<int>(v[0] & 0x3F);
    auto green = static_cast<int>(v[1] & 0x1F);
    auto blue = static_cast<int>(v[2] & 0x1F);
    auto scale = static_cast<int>(v[3] & 0x1F);
    const auto x0 = static_cast<int>((v[1] >> 6) & 1);
    const auto x1 = static_cast<int>((v[1] >> 5) & 1);
    const auto x2 = static_cast<int>((v[2] >> 6) & 1);
    const auto x3 = static_cast<int>((v[2] >> 5) & 1);
    const auto x4 = static_cast<int>((v[3] >> 7) & 1);
    const auto x5 = static_cast<int>((v[3] >> 6) & 1);
    const auto x6 = static_cast<int>((v[3] >> 5) & 1);
    const auto ohm = 1 << mode;
    if ((ohm & 0x30) != 0) {
        green |= x0 << 6;
    }
    if ((ohm & 0x3A) != 0) {
        green |= x1 << 5;
    }
    if ((ohm & 0x30) != 0) {
        blue |= x2 << 6;
    }
    if ((ohm & 0x3A) != 0) {
        blue |= x3 << 5;
    }
    if ((ohm & 0x3D) != 0) {
        scale |= x6 << 5;
    }
    if ((ohm & 0x2D) != 0) {
        scale |= x5 << 6;
    }
    if ((ohm & 0x04) != 0) {
        scale |= x4 << 7;
    }
    if ((ohm & 0x3B) != 0) {
        red |= x4 << 6;
    }
    if ((ohm & 0x04) != 0) {
        red |= x3 << 6;
    }
    if ((ohm & 0x10) != 0) {
        red |= x5 << 7;
    }
    if ((ohm & 0x0F) != 0) {
        red |= x2 << 7;
    }
    if ((ohm & 0x05) != 0) {
        red |= x1 << 8;
    }
    if ((ohm & 0x0A) != 0) {
        red |= x0 << 8;
    }
    if ((ohm & 0x05) != 0) {
        red |= x0 << 9;
    }
    if ((ohm & 0x02) != 0) {
        red |= x6 << 9;
    }
    if ((ohm & 0x01) != 0) {
        red |= x3 << 10;
    }
    if ((ohm & 0x02) != 0) {
        red |= x5 << 10;
    }
    constexpr std::array<int, 6> kShifts{1, 1, 2, 3, 4, 5};
    const auto shift = kShifts[static_cast<std::size_t>(mode)];
    red <<= shift;
    green <<= shift;
    blue <<= shift;
    scale <<= shift;
    if (mode != 5) {
        green = red - green;
        blue = red - blue;
    }
    if (majorComponent == 1) {
        std::swap(red, green);
    } else if (majorComponent == 2) {
        std::swap(red, blue);
    }
    setHdr(pair.second,
           std::clamp(red, 0, kMaxHdr),
           std::clamp(green, 0, kMaxHdr),
           std::clamp(blue, 0, kMaxHdr),
           kHdrOne);
    setHdr(pair.first,
           std::clamp(red - scale, 0, kMaxHdr),
           std::clamp(green - scale, 0, kMaxHdr),
           std::clamp(blue - scale, 0, kMaxHdr),
           kHdrOne);
}

// HDR endpoint mode 11 (Section 23.15.4).
void decodeHdrMode11(const unsigned *v, EndpointPair &pair) {
    const auto majorComponent = static_cast<int>(((v[4] & 0x80) >> 7) | ((v[5] & 0x80) >> 6));
    if (majorComponent == 3) {
        setHdr(pair.first,
               static_cast<int>(v[0] << 4),
               static_cast<int>(v[2] << 4),
               static_cast<int>((v[4] & 0x7F) << 5),
               kHdrOne);
        setHdr(pair.second,
               static_cast<int>(v[1] << 4),
               static_cast<int>(v[3] << 4),
               static_cast<int>((v[5] & 0x7F) << 5),
               kHdrOne);
        return;
    }
    const auto mode =
        static_cast<int>(((v[1] & 0x80) >> 7) | ((v[2] & 0x80) >> 6) | ((v[3] & 0x80) >> 5));
    auto va = static_cast<int>(v[0] | ((v[1] & 0x40) << 2));
    auto vb0 = static_cast<int>(v[2] & 0x3F);
    auto vb1 = static_cast<int>(v[3] & 0x3F);
    auto vc = static_cast<int>(v[1] & 0x3F);
    constexpr std::array<unsigned, 8> kDeltaBits{7, 6, 7, 6, 5, 6, 5, 6};
    auto vd0 =
        signExtend(static_cast<int>(v[4] & 0x7F), kDeltaBits[static_cast<std::size_t>(mode)]);
    auto vd1 =
        signExtend(static_cast<int>(v[5] & 0x7F), kDeltaBits[static_cast<std::size_t>(mode)]);
    const auto x0 = static_cast<int>((v[2] >> 6) & 1);
    const auto x1 = static_cast<int>((v[3] >> 6) & 1);
    const auto x2 = static_cast<int>((v[4] >> 6) & 1);
    const auto x3 = static_cast<int>((v[5] >> 6) & 1);
    const auto x4 = static_cast<int>((v[4] >> 5) & 1);
    const auto x5 = static_cast<int>((v[5] >> 5) & 1);
    const auto ohm = 1 << mode;
    if ((ohm & 0xA4) != 0) {
        va |= x0 << 9;
    }
    if ((ohm & 0x08) != 0) {
        va |= x2 << 9;
    }
    if ((ohm & 0x50) != 0) {
        va |= x4 << 9;
    }
    if ((ohm & 0x50) != 0) {
        va |= x5 << 10;
    }
    if ((ohm & 0xA0) != 0) {
        va |= x1 << 10;
    }
    if ((ohm & 0xC0) != 0) {
        va |= x2 << 11;
    }
    if ((ohm & 0x04) != 0) {
        vc |= x1 << 6;
    }
    if ((ohm & 0xE8) != 0) {
        vc |= x3 << 6;
    }
    if ((ohm & 0x20) != 0) {
        vc |= x2 << 7;
    }
    if ((ohm & 0x5B) != 0) {
        vb0 |= x0 << 6;
    }
    if ((ohm & 0x5B) != 0) {
        vb1 |= x1 << 6;
    }
    if ((ohm & 0x12) != 0) {
        vb0 |= x2 << 7;
    }
    if ((ohm & 0x12) != 0) {
        vb1 |= x3 << 7;
    }
    const auto shift = (mode >> 1) ^ 3;
    va <<= shift;
    vb0 <<= shift;
    vb1 <<= shift;
    vc <<= shift;
    vd0 *= 1 << shift;
    vd1 *= 1 << shift;
    std::array<int, 3> second{std::clamp(va, 0, kMaxHdr),
                              std::clamp(va - vb0, 0, kMaxHdr),
                              std::clamp(va - vb1, 0, kMaxHdr)};
    std::array<int, 3> first{std::clamp(va - vc, 0, kMaxHdr),
                             std::clamp(va - vb0 - vc - vd0, 0, kMaxHdr),
                             std::clamp(va - vb1 - vc - vd1, 0, kMaxHdr)};
    if (majorComponent == 1) {
        std::swap(first[0], first[1]);
        std::swap(second[0], second[1]);
    } else if (majorComponent == 2) {
        std::swap(first[0], first[2]);
        std::swap(second[0], second[2]);
    }
    setHdr(pair.first, first[0], first[1], first[2], kHdrOne);
    setHdr(pair.second, second[0], second[1], second[2], kHdrOne);
}

// Decode the endpoints of one partition from its unquantised values (Sections 23.14 and 23.15).
EndpointPair decodeEndpoints(unsigned mode, const unsigned *values) {
    EndpointPair pair;
    std::array<int, 8> v{};
    for (unsigned i = 0; i < 2 * ((mode >> 2) + 1); ++i) {
        v[i] = static_cast<int>(values[i]);
    }
    switch (mode) {
    case 0:
        setLdr(pair.first, v[0], v[0], v[0], kMaxByte);
        setLdr(pair.second, v[1], v[1], v[1], kMaxByte);
        break;
    case 1: {
        const auto l0 = (v[0] >> 2) | (v[1] & 0xC0);
        const auto l1 = std::min(l0 + (v[1] & 0x3F), kMaxByte);
        setLdr(pair.first, l0, l0, l0, kMaxByte);
        setLdr(pair.second, l1, l1, l1, kMaxByte);
        break;
    }
    case 2: {
        int y0;
        int y1;
        if (v[1] >= v[0]) {
            y0 = v[0] << 4;
            y1 = v[1] << 4;
        } else {
            y0 = (v[1] << 4) + 8;
            y1 = (v[0] << 4) - 8;
        }
        setHdr(pair.first, y0, y0, y0, kHdrOne);
        setHdr(pair.second, y1, y1, y1, kHdrOne);
        break;
    }
    case 3: {
        int y0;
        int d;
        if ((v[0] & 0x80) != 0) {
            y0 = ((v[1] & 0xE0) << 4) | ((v[0] & 0x7F) << 2);
            d = (v[1] & 0x1F) << 2;
        } else {
            y0 = ((v[1] & 0xF0) << 4) | ((v[0] & 0x7F) << 1);
            d = (v[1] & 0x0F) << 1;
        }
        const auto y1 = std::min(y0 + d, kMaxHdr);
        setHdr(pair.first, y0, y0, y0, kHdrOne);
        setHdr(pair.second, y1, y1, y1, kHdrOne);
        break;
    }
    case 4:
        setLdr(pair.first, v[0], v[0], v[0], v[2]);
        setLdr(pair.second, v[1], v[1], v[1], v[3]);
        break;
    case 5:
        bitTransferSigned(v[1], v[0]);
        bitTransferSigned(v[3], v[2]);
        setLdr(pair.first, v[0], v[0], v[0], v[2]);
        setLdr(pair.second, v[0] + v[1], v[0] + v[1], v[0] + v[1], v[2] + v[3]);
        break;
    case 6:
        setLdr(pair.first, v[0] * v[3] >> 8, v[1] * v[3] >> 8, v[2] * v[3] >> 8, kMaxByte);
        setLdr(pair.second, v[0], v[1], v[2], kMaxByte);
        break;
    case 7: {
        std::array<unsigned, 4> raw{values[0], values[1], values[2], values[3]};
        decodeHdrMode7(raw.data(), pair);
        break;
    }
    case 8:
    case 12: {
        const auto alpha0 = mode == 12 ? v[6] : kMaxByte;
        const auto alpha1 = mode == 12 ? v[7] : kMaxByte;
        if (v[1] + v[3] + v[5] >= v[0] + v[2] + v[4]) {
            setLdr(pair.first, v[0], v[2], v[4], alpha0);
            setLdr(pair.second, v[1], v[3], v[5], alpha1);
        } else {
            blueContract(pair.first, v[1], v[3], v[5], alpha1);
            blueContract(pair.second, v[0], v[2], v[4], alpha0);
        }
        break;
    }
    case 9:
    case 13: {
        bitTransferSigned(v[1], v[0]);
        bitTransferSigned(v[3], v[2]);
        bitTransferSigned(v[5], v[4]);
        if (mode == 13) {
            bitTransferSigned(v[7], v[6]);
        }
        const auto alpha0 = mode == 13 ? v[6] : kMaxByte;
        const auto alpha1 = mode == 13 ? v[6] + v[7] : kMaxByte;
        if (v[1] + v[3] + v[5] >= 0) {
            setLdr(pair.first, v[0], v[2], v[4], alpha0);
            setLdr(pair.second, v[0] + v[1], v[2] + v[3], v[4] + v[5], alpha1);
        } else {
            blueContract(pair.first, v[0] + v[1], v[2] + v[3], v[4] + v[5], alpha1);
            blueContract(pair.second, v[0], v[2], v[4], alpha0);
        }
        break;
    }
    case 10:
        setLdr(pair.first, v[0] * v[3] >> 8, v[1] * v[3] >> 8, v[2] * v[3] >> 8, v[4]);
        setLdr(pair.second, v[0], v[1], v[2], v[5]);
        break;
    case 11:
        decodeHdrMode11(values, pair);
        break;
    case 14:
        decodeHdrMode11(values, pair);
        pair.first.values[kAlphaChannel] = v[6];
        pair.second.values[kAlphaChannel] = v[7];
        pair.first.hdr[kAlphaChannel] = false;
        pair.second.hdr[kAlphaChannel] = false;
        break;
    default: {
        decodeHdrMode11(values, pair);
        const auto alphaMode = ((v[6] >> 7) & 1) | ((v[7] >> 6) & 2);
        auto a6 = v[6] & 0x7F;
        auto a7 = v[7] & 0x7F;
        if (alphaMode == 3) {
            pair.first.values[kAlphaChannel] = a6 << 5;
            pair.second.values[kAlphaChannel] = a7 << 5;
        } else {
            a6 |= (a7 << (alphaMode + 1)) & 0x780;
            a7 &= 0x3F >> alphaMode;
            a7 ^= 0x20 >> alphaMode;
            a7 -= 0x20 >> alphaMode;
            a6 <<= 4 - alphaMode;
            a7 *= 1 << (4 - alphaMode);
            a7 = std::clamp(a7 + a6, 0, kMaxHdr);
            pair.first.values[kAlphaChannel] = a6;
            pair.second.values[kAlphaChannel] = a7;
        }
        break;
    }
    }
    return pair;
}

std::uint32_t hash52(std::uint32_t p) {
    p ^= p >> 15;
    p -= p << 17;
    p += p << 7;
    p += p << 4;
    p ^= p >> 5;
    p += p << 16;
    p ^= p >> 7;
    p ^= p >> 3;
    p ^= p << 6;
    p ^= p >> 17;
    return p;
}

// The partition of texel (x, y) (Section 23.21).
unsigned selectPartition(unsigned seed, unsigned x, unsigned y, unsigned count, bool smallBlock) {
    if (smallBlock) {
        x <<= 1;
        y <<= 1;
    }
    seed += (count - 1) * 1024;
    const auto random = hash52(seed);
    std::array<unsigned, 12> seeds{};
    constexpr std::array<unsigned, 12> kShifts{0, 4, 8, 12, 16, 20, 24, 28, 18, 22, 26, 30};
    for (std::size_t i = 0; i < seeds.size(); ++i) {
        seeds[i] = (random >> kShifts[i]) & 0xF;
    }
    seeds[11] = ((random >> 30) | (random << 2)) & 0xF;
    for (auto &value : seeds) {
        value *= value;
    }
    unsigned shift1;
    unsigned shift2;
    if ((seed & 1) != 0) {
        shift1 = (seed & 2) != 0 ? 4 : 5;
        shift2 = count == 3 ? 6 : 5;
    } else {
        shift1 = count == 3 ? 6 : 5;
        shift2 = (seed & 2) != 0 ? 4 : 5;
    }
    const auto shift3 = (seed & 0x10) != 0 ? shift1 : shift2;
    for (std::size_t i = 0; i < 8; ++i) {
        seeds[i] >>= i % 2 == 0 ? shift1 : shift2;
    }
    for (std::size_t i = 8; i < 12; ++i) {
        seeds[i] >>= shift3;
    }
    // The z terms are zero for 2D blocks.
    auto a = (seeds[0] * x + seeds[1] * y + (random >> 14)) & 0x3F;
    auto b = (seeds[2] * x + seeds[3] * y + (random >> 10)) & 0x3F;
    auto c = (seeds[4] * x + seeds[5] * y + (random >> 6)) & 0x3F;
    auto d = (seeds[6] * x + seeds[7] * y + (random >> 2)) & 0x3F;
    if (count < 4) {
        d = 0;
    }
    if (count < 3) {
        c = 0;
    }
    if (a >= b && a >= c && a >= d) {
        return 0;
    }
    if (b >= c && b >= d) {
        return 1;
    }
    if (c >= d) {
        return 2;
    }
    return 3;
}

std::uint16_t hdrToHalf(int value) {
    const auto exponent = (value & 0xF800) >> 11;
    const auto mantissa = value & 0x7FF;
    int scaled;
    if (mantissa < 512) {
        scaled = 3 * mantissa;
    } else if (mantissa >= 1536) {
        scaled = 5 * mantissa - 2048;
    } else {
        scaled = 4 * mantissa - 512;
    }
    const auto half = static_cast<std::uint16_t>((exponent << 10) + (scaled >> 3));
    return (half & 0x7FFF) >= kHalfInfinity ? kLargestFiniteHalf : half;
}

std::uint8_t interpolateChannel(int first, int second, bool hdr, unsigned weight) {
    const auto w = static_cast<int>(weight);
    if (hdr) {
        const auto value = ((first << 4) * (64 - w) + (second << 4) * w + 32) >> 6;
        return halfToUnorm8(hdrToHalf(value));
    }
    const auto value = ((first * 257) * (64 - w) + (second * 257) * w + 32) >> 6;
    return static_cast<std::uint8_t>(value >> 8);
}

struct BlockMode {
    unsigned width;
    unsigned height;
    bool dualPlane;
    unsigned range;
};

// The weight grid of a 2D block mode (Table 147), or nothing for a reserved mode.
std::optional<BlockMode> decodeBlockMode(unsigned mode) {
    const auto bit = [mode](unsigned index) { return (mode >> index) & 1; };
    unsigned width;
    unsigned height;
    unsigned rho;
    bool dualPlane = bit(10) != 0;
    unsigned precision = bit(9);
    if ((mode & 3) != 0) {
        rho = (mode & 3) << 1 | bit(4);
        const auto a = (mode >> 5) & 3;
        const auto b = (mode >> 7) & 3;
        switch ((mode >> 2) & 3) {
        case 0:
            width = b + 4;
            height = a + 2;
            break;
        case 1:
            width = b + 8;
            height = a + 2;
            break;
        case 2:
            width = a + 2;
            height = b + 8;
            break;
        default:
            if (bit(8) == 0) {
                width = a + 2;
                height = bit(7) + 6;
            } else {
                width = bit(7) + 2;
                height = a + 2;
            }
            break;
        }
    } else {
        if ((mode & 0xF) == 0) {
            return std::nullopt;
        }
        rho = ((mode >> 2) & 3) << 1 | bit(4);
        const auto a = (mode >> 5) & 3;
        switch ((mode >> 7) & 3) {
        case 0:
            width = 12;
            height = a + 2;
            break;
        case 1:
            width = a + 2;
            height = 12;
            break;
        case 2:
            width = a + 6;
            height = ((mode >> 9) & 3) + 6;
            dualPlane = false;
            precision = 0;
            break;
        default:
            if (bit(6) != 0) {
                return std::nullopt;
            }
            width = bit(5) != 0 ? 10 : 6;
            height = bit(5) != 0 ? 6 : 10;
            break;
        }
    }
    if (rho < 2) {
        return std::nullopt;
    }
    return BlockMode{width, height, dualPlane, (rho - 2) + 6 * precision};
}

void fill(Texels &texels, const Color &color) {
    texels.fill(color);
}

std::uint8_t unorm16ToByte(unsigned value) {
    return static_cast<std::uint8_t>(value >> 8);
}

void decodeVoidExtent(const Bits &bits, Texels &texels) {
    // Bits 10 and 11 are reserved and must be 1.
    if (bits.read(10, 2) != 3) {
        fill(texels, kErrorColor);
        return;
    }
    const auto minS = bits.read(12, 13);
    const auto maxS = bits.read(25, 13);
    const auto minT = bits.read(38, 13);
    const auto maxT = bits.read(51, 13);
    constexpr unsigned kAllOnes = 0x1FFF;
    const bool ignored =
        minS == kAllOnes && maxS == kAllOnes && minT == kAllOnes && maxT == kAllOnes;
    if (!ignored && (minS >= maxS || minT >= maxT)) {
        fill(texels, kErrorColor);
        return;
    }
    Color color;
    const bool hdr = bits.read(9, 1) != 0;
    for (unsigned c = 0; c < kChannelCount; ++c) {
        const auto value = bits.read(64 + 16 * c, 16);
        color[c] = hdr ? halfToUnorm8(static_cast<std::uint16_t>(value)) : unorm16ToByte(value);
    }
    fill(texels, color);
}

void decodeBlock(Bytes block, unsigned blockWidth, unsigned blockHeight, Texels &texels) {
    const Bits bits(block);
    const auto modeBits = bits.read(0, 11);
    if ((modeBits & 0x1FF) == 0x1FC) {
        decodeVoidExtent(bits, texels);
        return;
    }
    const auto mode = decodeBlockMode(modeBits);
    const auto partitions = bits.read(11, 2) + 1;
    if (!mode || mode->width > blockWidth || mode->height > blockHeight ||
        (mode->dualPlane && partitions == kMaxPartitions)) {
        fill(texels, kErrorColor);
        return;
    }
    const auto planes = mode->dualPlane ? 2U : 1U;
    const auto weightCount = mode->width * mode->height * planes;
    const auto &weightRange = kRanges[mode->range];
    const auto weightBits = sequenceBits(weightCount, weightRange);
    if (weightCount > kMaxWeights || weightBits < kMinWeightBits || weightBits > kMaxWeightBits) {
        fill(texels, kErrorColor);
        return;
    }

    // Colour endpoint modes (Section 23.11).
    std::array<unsigned, kMaxPartitions> endpointModes{};
    unsigned partitionIndex = 0;
    unsigned configBits;
    unsigned colorStart;
    unsigned extraBitsBelowWeights = 0;
    if (partitions == 1) {
        endpointModes[0] = bits.read(13, 4);
        configBits = 17;
        colorStart = 17;
    } else {
        partitionIndex = bits.read(13, 10);
        const auto field = bits.read(23, 6);
        colorStart = 29;
        if ((field & 3) == 0) {
            for (unsigned p = 0; p < partitions; ++p) {
                endpointModes[p] = field >> 2;
            }
            configBits = 29;
        } else {
            extraBitsBelowWeights = 3 * partitions - 4;
            const auto extra =
                bits.read(kBlockBits - weightBits - extraBitsBelowWeights, extraBitsBelowWeights);
            const auto combined = field | extra << 6;
            const auto baseClass = (field & 3) - 1;
            for (unsigned p = 0; p < partitions; ++p) {
                const auto classBit = (combined >> (2 + p)) & 1;
                const auto low = (combined >> (2 + partitions + 2 * p)) & 3;
                endpointModes[p] = (baseClass + classBit) << 2 | low;
            }
            configBits = 25 + 3 * partitions;
        }
    }
    unsigned componentSelector = 0;
    if (mode->dualPlane) {
        componentSelector = bits.read(kBlockBits - weightBits - extraBitsBelowWeights - 2, 2);
        configBits += 2;
    }
    unsigned colorValueCount = 0;
    for (unsigned p = 0; p < partitions; ++p) {
        colorValueCount += 2 * ((endpointModes[p] >> 2) + 1);
    }
    if (colorValueCount > kMaxColorValues || configBits + weightBits > kBlockBits) {
        fill(texels, kErrorColor);
        return;
    }
    const auto remaining = kBlockBits - configBits - weightBits;
    if (remaining < (13 * colorValueCount + 4) / 5) {
        fill(texels, kErrorColor);
        return;
    }
    auto colorRange = kRanges.size() - 1;
    while (colorRange > kMinColorRange &&
           sequenceBits(colorValueCount, kRanges[colorRange]) > remaining) {
        --colorRange;
    }

    std::array<unsigned, kMaxWeights> colorValues{};
    decodeSequence(bits,
                   colorStart,
                   sequenceBits(colorValueCount, kRanges[colorRange]),
                   colorValueCount,
                   kRanges[colorRange],
                   colorValues);
    for (unsigned i = 0; i < colorValueCount; ++i) {
        colorValues[i] = unquantizeColor(colorValues[i], kRanges[colorRange]);
    }
    std::array<EndpointPair, kMaxPartitions> endpoints{};
    unsigned offset = 0;
    for (unsigned p = 0; p < partitions; ++p) {
        endpoints[p] = decodeEndpoints(endpointModes[p], colorValues.data() + offset);
        offset += 2 * ((endpointModes[p] >> 2) + 1);
    }

    std::array<unsigned, kMaxWeights> rawWeights{};
    decodeSequence(bits.reversed(), 0, weightBits, weightCount, weightRange, rawWeights);
    // Each plane has room for one row and one texel past the grid. At the edges, bilinear infill
    // reads those entries with a weight of zero.
    std::array<std::array<unsigned, kMaxWeights + kMaxBlockSide + 1>, 2> grid{};
    for (unsigned i = 0; i < weightCount; ++i) {
        const auto value = unquantizeWeight(rawWeights[i], weightRange);
        grid[i % planes][i / planes] = value;
    }

    const auto scaleS = (1024 + blockWidth / 2) / (blockWidth - 1);
    const auto scaleT = (1024 + blockHeight / 2) / (blockHeight - 1);
    const bool smallBlock = blockWidth * blockHeight < 31;
    for (unsigned y = 0; y < blockHeight; ++y) {
        for (unsigned x = 0; x < blockWidth; ++x) {
            const auto gs = (scaleS * x * (mode->width - 1) + 32) >> 6;
            const auto gt = (scaleT * y * (mode->height - 1) + 32) >> 6;
            const auto js = gs >> 4;
            const auto fs = gs & 0xF;
            const auto jt = gt >> 4;
            const auto ft = gt & 0xF;
            const auto w11 = (fs * ft + 8) >> 4;
            const auto w10 = ft - w11;
            const auto w01 = fs - w11;
            const auto w00 = 16 - fs - ft + w11;
            const auto base = js + jt * mode->width;
            std::array<unsigned, 2> weights{};
            for (unsigned plane = 0; plane < planes; ++plane) {
                const auto &g = grid[plane];
                weights[plane] = (g[base] * w00 + g[base + 1] * w01 + g[base + mode->width] * w10 +
                                  g[base + mode->width + 1] * w11 + 8) >>
                                 4;
            }
            const auto partition =
                partitions > 1 ? selectPartition(partitionIndex, x, y, partitions, smallBlock) : 0;
            const auto &pair = endpoints[partition];
            Color color;
            for (unsigned c = 0; c < kChannelCount; ++c) {
                const auto weight =
                    mode->dualPlane && c == componentSelector ? weights[1] : weights[0];
                color[c] = interpolateChannel(
                    pair.first.values[c], pair.second.values[c], pair.first.hdr[c], weight);
            }
            texels[y * blockWidth + x] = color;
        }
    }
}

} // namespace

std::expected<void, Error>
decodeAstc(Bytes data, unsigned blockWidth, unsigned blockHeight, Image &image) {
    const auto blocksX = (static_cast<std::size_t>(image.width) + blockWidth - 1) / blockWidth;
    const auto blocksY = (static_cast<std::size_t>(image.height) + blockHeight - 1) / blockHeight;
    const auto body = slice(data, 0, blocksX * blocksY * kBlockSize, "ASTC data");
    if (!body) {
        return std::unexpected(body.error());
    }
    Texels texels{};
    for (std::size_t blockY = 0; blockY < blocksY; ++blockY) {
        for (std::size_t blockX = 0; blockX < blocksX; ++blockX) {
            decodeBlock(body->subspan((blockY * blocksX + blockX) * kBlockSize, kBlockSize),
                        blockWidth,
                        blockHeight,
                        texels);
            for (unsigned y = 0; y < blockHeight && blockY * blockHeight + y < image.height; ++y) {
                for (unsigned x = 0; x < blockWidth && blockX * blockWidth + x < image.width; ++x) {
                    setPixel(image,
                             static_cast<std::uint32_t>(blockX * blockWidth + x),
                             static_cast<std::uint32_t>(blockY * blockHeight + y),
                             texels[y * blockWidth + x]);
                }
            }
        }
    }
    return {};
}

} // namespace Pvr::Detail
