#import "QPSpotlightImporter.h"

#include <cstdint>
#include <span>
#include <string>

#include <fmt/format.h>

#include "pvr/pvr.h"

namespace {

// Files larger than 256 MiB are not read.
constexpr NSUInteger kMaxFileSize = 256U * 1024 * 1024;

NSString *fromUtf8(const std::string &text) {
    return [[NSString alloc] initWithBytes:text.data()
                                    length:text.size()
                                  encoding:NSUTF8StringEncoding];
}

NSError *notTexture(NSURL *url) {
    return [NSError errorWithDomain:@"sh.tat.quickpvr"
                               code:1
                           userInfo:@{
                               NSLocalizedDescriptionKey :
                                   [NSString stringWithFormat:@"%@ is not a PVR texture.", url.path]
                           }];
}

} // namespace

@implementation QPSpotlightImporter

- (BOOL)updateAttributes:(CSSearchableItemAttributeSet *)attributes
            forFileAtURL:(NSURL *)contentURL
                   error:(NSError **)error {
    NSData *data = [NSData dataWithContentsOfURL:contentURL
                                         options:NSDataReadingMappedIfSafe
                                           error:error];
    if (data == nil) {
        return NO;
    }
    const auto decoded = data.length > kMaxFileSize ?
                             std::expected<Pvr::DecodeResult, Pvr::Error>(
                                 std::unexpected(Pvr::Error{Pvr::ErrorCode::TooLarge, ""})) :
                             Pvr::decode(std::span<const std::uint8_t>(
                                 static_cast<const std::uint8_t *>(data.bytes), data.length));
    if (!decoded) {
        if (error != nullptr) {
            *error = notTexture(contentURL);
        }
        return NO;
    }
    const auto details = Pvr::describe(*decoded);
    if (details.width && details.height) {
        attributes.pixelWidth = @(*details.width);
        attributes.pixelHeight = @(*details.height);
        attributes.pixelCount = @(static_cast<std::uint64_t>(*details.width) * *details.height);
    }
    if (details.bitsPerPixel.value_or(0) != 0) {
        attributes.bitsPerSample = @(*details.bitsPerPixel);
    }
    attributes.codecs = @[ fromUtf8(std::string(Pvr::containerName(details.container))) ];
    auto description = details.format;
    if (details.container == Pvr::Container::DreamcastPack) {
        description = fmt::format("{} textures; {}", details.textureCount, description);
    }
    if (!description.empty()) {
        attributes.contentDescription = fromUtf8(description);
    }
    return YES;
}

@end
