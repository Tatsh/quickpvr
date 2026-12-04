/**
 * @file
 * QuickLook preview extension for PVR textures and texture packs.
 */
#import <QuickLookUI/QuickLookUI.h>

NS_ASSUME_NONNULL_BEGIN

/** Data-based QuickLook preview of PVR textures and texture packs. */
@interface QPPreviewProvider : QLPreviewProvider <QLPreviewingController>
@end

NS_ASSUME_NONNULL_END

// code: language=Objective-C
// kate: hl Objective-C;
// vim: set ft=objc :
