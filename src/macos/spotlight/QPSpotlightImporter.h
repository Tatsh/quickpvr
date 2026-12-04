/**
 * @file
 * Spotlight import extension for PVR textures and texture packs.
 */
#import <CoreSpotlight/CoreSpotlight.h>

NS_ASSUME_NONNULL_BEGIN

/**
 * Spotlight attributes of PVR textures and texture packs: dimensions, bit depth, container, and
 * pixel format. Finder shows them under More Info in Get Info.
 */
@interface QPSpotlightImporter : CSImportExtension
@end

NS_ASSUME_NONNULL_END

// code: language=Objective-C
// kate: hl Objective-C;
// vim: set ft=objc :
