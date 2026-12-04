/**
 * @file
 * Helpers shared by the decoders of each container and pixel format.
 */
#pragma once

#include <array>
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <span>
#include <string>
#include <string_view>

#include "pvr.h"

/** Helpers shared by the decoders. */
namespace Pvr::Detail {

/** Read-only view of encoded data. */
using Bytes = std::span<const std::uint8_t>;

/**
 * Build an error to return through `std::expected`.
 *
 * @param code Kind of failure.
 * @param message Sentence describing the failure.
 * @return The error, ready to return from a function whose result is a `std::expected`.
 */
std::unexpected<Error> fail(ErrorCode code, std::string message);

/**
 * Format a value as two or more lower-case hexadecimal digits with a `0x` prefix.
 *
 * @param value The value.
 * @return The text, such as `0x0d`.
 */
std::string hex(unsigned value);

/**
 * Whether `[offset, offset + length)` lies inside @p data.
 *
 * @param data The data.
 * @param offset Start of the range.
 * @param length Length of the range in bytes.
 * @return `true` when the whole range lies inside @p data.
 */
inline bool hasRange(Bytes data, std::size_t offset, std::size_t length) {
    return offset <= data.size() && length <= data.size() - offset;
}

/**
 * The bytes `[offset, offset + length)` of @p data.
 *
 * @param data The data.
 * @param offset Start of the range.
 * @param length Length of the range in bytes.
 * @param what Description of the bytes, used in the error message.
 * @return The bytes, or an `ErrorCode::Truncated` error.
 */
std::expected<Bytes, Error>
slice(Bytes data, std::size_t offset, std::size_t length, std::string_view what);

/**
 * Whether @p data has @p magic at @p offset.
 *
 * @param data The data.
 * @param offset Position of the magic.
 * @param magic The expected bytes.
 * @return `true` when the bytes at @p offset match @p magic.
 */
inline bool startsWith(Bytes data, std::size_t offset, std::string_view magic) {
    return hasRange(data, offset, magic.size()) &&
           std::memcmp(data.data() + offset, magic.data(), magic.size()) == 0;
}

/**
 * Read a little-endian unsigned integer. The range must lie inside @p data.
 *
 * @param data The data.
 * @param offset Position of the first byte.
 * @param byteCount Number of bytes, from 1 to 8.
 * @return The value.
 */
inline std::uint64_t loadUint(Bytes data, std::size_t offset, unsigned byteCount) {
    assert(hasRange(data, offset, byteCount));
    std::uint64_t value = 0;
    for (unsigned i = 0; i < byteCount; ++i) {
        value |= static_cast<std::uint64_t>(data[offset + i]) << (8 * i);
    }
    return value;
}

/**
 * Read a little-endian 16-bit value. The range must lie inside @p data.
 *
 * @param data The data.
 * @param offset Position of the first byte.
 * @return The value.
 */
inline std::uint16_t loadU16(Bytes data, std::size_t offset) {
    return static_cast<std::uint16_t>(loadUint(data, offset, 2));
}

/**
 * Read a little-endian 32-bit value. The range must lie inside @p data.
 *
 * @param data The data.
 * @param offset Position of the first byte.
 * @return The value.
 */
inline std::uint32_t loadU32(Bytes data, std::size_t offset) {
    return static_cast<std::uint32_t>(loadUint(data, offset, 4));
}

/**
 * Read a little-endian 64-bit value. The range must lie inside @p data.
 *
 * @param data The data.
 * @param offset Position of the first byte.
 * @return The value.
 */
inline std::uint64_t loadU64(Bytes data, std::size_t offset) {
    return loadUint(data, offset, 8);
}

/**
 * Allocate a transparent black image.
 *
 * @param width Width in pixels.
 * @param height Height in pixels.
 * @param format Description of the source pixel format, stored in Image::format.
 * @param options Limits the image must respect.
 * @return The image, or an `ErrorCode::Invalid` (zero dimension) or `ErrorCode::TooLarge` error.
 */
std::expected<Image, Error>
makeImage(std::uint32_t width, std::uint32_t height, std::string format, const Options &options);

/**
 * Store one pixel. The coordinates must lie inside the image.
 *
 * @param image The image to write to.
 * @param x Column, counted from the left.
 * @param y Row, counted from the top.
 * @param color The pixel.
 */
inline void setPixel(Image &image, std::uint32_t x, std::uint32_t y, const Color &color) {
    assert(x < image.width && y < image.height);
    const auto offset = (static_cast<std::size_t>(y) * image.width + x) * 4;
    std::memcpy(image.rgba.data() + offset, color.data(), color.size());
}

/**
 * Widen a field to 8 bits by bit replication.
 *
 * @param value The field, in its low @p bits bits.
 * @param bits Width of the field. A field of 8 bits or more is reduced to its top 8 bits.
 * @return The 8-bit value. All ones become 255, and a field of 0 bits becomes 255.
 */
std::uint8_t expandBits(std::uint64_t value, unsigned bits);

/**
 * Extract the channel selected by a mask and widen it to 8 bits.
 *
 * @param pixel The packed pixel.
 * @param mask The bits of the channel. They must be contiguous.
 * @return The 8-bit channel, or 255 when @p mask is zero.
 */
std::uint8_t maskedChannel(std::uint64_t pixel, std::uint64_t mask);

/**
 * Whether a value is a power of two.
 *
 * @param value The value.
 * @return `true` for a power of two. Zero is not a power of two.
 */
inline bool isPowerOfTwo(std::uint64_t value) {
    return std::has_single_bit(value);
}

/**
 * Offset of a texel in a twiddled (Morton order) texture. A non-square texture is a row or column
 * of square twiddled blocks.
 *
 * @param x Column of the texel.
 * @param y Row of the texel.
 * @param width Width of the texture, a power of two.
 * @param height Height of the texture, a power of two.
 * @return The texel index, below `width * height`.
 */
std::size_t
twiddledIndex(std::uint32_t x, std::uint32_t y, std::uint32_t width, std::uint32_t height);

/**
 * Reverse the row order.
 *
 * @param image The image to flip in place.
 */
void flipVertical(Image &image);

/**
 * Reverse the column order.
 *
 * @param image The image to flip in place.
 */
void flipHorizontal(Image &image);

/**
 * Convert premultiplied alpha to straight alpha. Fully transparent and opaque pixels are not
 * changed.
 *
 * @param image The image to convert in place.
 */
void unpremultiply(Image &image);

/**
 * Convert one full-range BT.601 sample to an opaque colour.
 *
 * @param luma Luma (Y), from 0 to 255.
 * @param blueDifference Blue-difference chroma (Cb), from 0 to 255 with 128 as zero.
 * @param redDifference Red-difference chroma (Cr), from 0 to 255 with 128 as zero.
 * @return The colour, with each channel clamped to 0 to 255.
 */
Color yuvToRgb(int luma, int blueDifference, int redDifference);

/**
 * Decode packed YUV 4:2:2 into an image.
 *
 * @param data The pixel data.
 * @param uyvy Whether the byte order is UYVY rather than YUY2.
 * @param image The image to fill. It must already be sized.
 * @return Nothing, or an `ErrorCode::Truncated` error.
 */
std::expected<void, Error> decodeYuv422(Bytes data, bool uyvy, Image &image);

/** Block-compressed formats made of 4x4 texel blocks. */
enum class BlockFormat {
    Bc1,           /*!< BC1 (DXT1) without punch-through alpha. */
    Bc1Alpha,      /*!< BC1 (DXT1) with punch-through alpha. */
    Bc2,           /*!< BC2 (DXT2 and DXT3). */
    Bc3,           /*!< BC3 (DXT4 and DXT5). */
    Bc4,           /*!< BC4, one channel. */
    Bc5,           /*!< BC5, two channels. */
    Bc6hUnsigned,  /*!< BC6H with unsigned half-float values. */
    Bc6hSigned,    /*!< BC6H with signed half-float values. */
    Bc7,           /*!< BC7. */
    Etc2Rgb,       /*!< ETC2 RGB and ETC1. */
    Etc2RgbA1,     /*!< ETC2 RGB with punch-through alpha. */
    Etc2Rgba,      /*!< ETC2 RGBA, with alpha in an EAC block. */
    EacR11,        /*!< EAC R11, one unsigned channel. */
    EacR11Signed,  /*!< EAC R11, one signed channel. */
    EacRg11,       /*!< EAC RG11, two unsigned channels. */
    EacRg11Signed, /*!< EAC RG11, two signed channels. */
};

/** Number of texels in a 4x4 block. */
constexpr std::size_t kTexelsPerBlock = 16;

/** A decoded 4x4 block of 16 RGBA texels in row-major order. */
using TexelBlock = std::array<std::uint8_t, kTexelsPerBlock * 4>;

/**
 * Decode one ETC2 or EAC block.
 *
 * @param block The block, 8 bytes, or 16 bytes for BlockFormat::Etc2Rgba and the RG11 formats.
 * @param format One of the ETC2 and EAC formats.
 * @param out Receives the texels. A signed EAC channel maps -1 to 0 and 1 to 255. A red-only
 * block repeats red in green and blue, and a red-green block sets blue to 0.
 */
void decodeEtcBlock(Bytes block, BlockFormat format, TexelBlock &out);

/**
 * Decode one BC6H block. Half-float values are clamped to [0, 1] and scaled to 8 bits.
 *
 * @param block The block, 16 bytes.
 * @param isSigned Whether the values are signed.
 * @param out Receives the texels, all opaque. A reserved mode decodes to black.
 */
void decodeBc6hBlock(Bytes block, bool isSigned, TexelBlock &out);

/**
 * Decode one BC7 block.
 *
 * @param block The block, 16 bytes.
 * @param out Receives the texels. A reserved mode decodes to transparent black.
 */
void decodeBc7Block(Bytes block, TexelBlock &out);

/**
 * Convert a 16-bit half float to an 8-bit unsigned normalised value.
 *
 * @param half The bits of the half float.
 * @return The value clamped to [0, 1] and scaled to 255. Negative values and NaN become 0.
 */
std::uint8_t halfToUnorm8(std::uint16_t half);

/**
 * Decode an image of 4x4 blocks in row-major block order.
 *
 * @param data The blocks.
 * @param format The block format.
 * @param image The image to fill. It must already be sized.
 * @return Nothing, or an `ErrorCode::Truncated` error.
 */
std::expected<void, Error> decodeBlocks(Bytes data, BlockFormat format, Image &image);

/**
 * Decode PVRTC 1 data.
 *
 * @param data The blocks.
 * @param twoBitsPerPixel Whether the data is 2 bpp rather than 4 bpp.
 * @param image The image to fill. It must already be sized.
 * @return Nothing, or an `ErrorCode::Unsupported` (dimensions) or `ErrorCode::Truncated` error.
 */
std::expected<void, Error> decodePvrtc(Bytes data, bool twoBitsPerPixel, Image &image);

/**
 * Decode PVRTC-II data.
 *
 * @param data The blocks.
 * @param twoBitsPerPixel Whether the data is 2 bpp rather than 4 bpp.
 * @param image The image to fill. It must already be sized.
 * @return Nothing, or an `ErrorCode::Truncated` error.
 */
std::expected<void, Error> decodePvrtc2(Bytes data, bool twoBitsPerPixel, Image &image);

/**
 * Decode 2D ASTC data. LDR channels keep the top 8 bits of the interpolated value, HDR channels
 * are clamped to [0, 1], and illegal blocks decode to opaque magenta.
 *
 * @param data The 16-byte blocks in raster order.
 * @param blockWidth Width of the block footprint, from 4 to 12.
 * @param blockHeight Height of the block footprint, from 4 to 12.
 * @param image The image to fill. It must already be sized.
 * @return Nothing, or an `ErrorCode::Truncated` error.
 */
std::expected<void, Error>
decodeAstc(Bytes data, unsigned blockWidth, unsigned blockHeight, Image &image);

/**
 * Whether data has a PowerVR legacy header.
 *
 * @param data The file contents.
 * @return `true` when the header matches.
 */
bool looksLikeLegacy(Bytes data);

/**
 * Whether data could be headerless PVRTC from `texturetool`. The size of the data is the only
 * evidence.
 *
 * @param data The file contents.
 * @return `true` when the size matches a square PVRTC texture.
 */
bool looksLikeApplePvrtc(Bytes data);

/**
 * Whether data starts with a `PVRT` chunk, optionally after a `GBIX` chunk.
 *
 * @param data The file contents.
 * @return `true` when the chunks match.
 */
bool looksLikeDreamcast(Bytes data);

/**
 * Whether data is a Dreamcast texture pack.
 *
 * @param data The file contents.
 * @return `true` when the table of contents points at `PVRT` chunks.
 */
bool looksLikeDreamcastPack(Bytes data);

/**
 * Decode a PowerVR legacy texture.
 *
 * @param data The file contents.
 * @param options Decoder settings.
 * @return The decoded texture, or the reason decoding failed.
 */
std::expected<DecodeResult, Error> decodeLegacy(Bytes data, const Options &options);

/**
 * Decode a PowerVR version 3 texture.
 *
 * @param data The file contents.
 * @param options Decoder settings.
 * @return The decoded texture, or the reason decoding failed.
 */
std::expected<DecodeResult, Error> decodeVersion3(Bytes data, const Options &options);

/**
 * Decode headerless PVRTC.
 *
 * @param data The file contents.
 * @param options Decoder settings.
 * @return The decoded texture, or the reason decoding failed.
 */
std::expected<DecodeResult, Error> decodeApplePvrtc(Bytes data, const Options &options);

/**
 * Decode a Dreamcast texture.
 *
 * @param data The file contents.
 * @param options Decoder settings.
 * @return The decoded texture, or the reason decoding failed.
 */
std::expected<DecodeResult, Error> decodeDreamcast(Bytes data, const Options &options);

/**
 * Decode a Dreamcast texture pack.
 *
 * @param data The file contents.
 * @param options Decoder settings.
 * @return The decoded textures and the entries that failed, or an error when no entry decodes.
 */
std::expected<DecodeResult, Error> decodeDreamcastPack(Bytes data, const Options &options);

} // namespace Pvr::Detail
