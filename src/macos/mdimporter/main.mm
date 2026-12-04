// Spotlight importer for PowerVR and Sega Dreamcast PVR textures. Finder shows the attributes it
// sets under More Info in Get Info, and Spotlight can search them.

#include <atomic>
#include <cstdint>
#include <new>
#include <span>
#include <string>

#include <fmt/format.h>

#include <CoreFoundation/CFPlugInCOM.h>
#include <CoreServices/CoreServices.h>
#import <Foundation/Foundation.h>

#include "pvr/pvr.h"

namespace {

// Files larger than 256 MiB are not read.
constexpr NSUInteger kMaxFileSize = 256U * 1024 * 1024;

struct Importer {
    MDImporterInterfaceStruct *interface;
    CFUUIDRef factoryId;
    std::atomic<ULONG> referenceCount;
};

NSString *fromUtf8(const std::string &text) {
    return [[NSString alloc] initWithBytes:text.data()
                                    length:text.size()
                                  encoding:NSUTF8StringEncoding];
}

Boolean importData(void *, CFMutableDictionaryRef attributes, CFStringRef, CFStringRef path) {
    @autoreleasepool {
        NSData *data = [NSData dataWithContentsOfFile:(__bridge NSString *)path
                                              options:NSDataReadingMappedIfSafe
                                                error:nil];
        if (data == nil || data.length > kMaxFileSize) {
            return false;
        }
        const auto decoded = Pvr::decode(std::span<const std::uint8_t>(
            static_cast<const std::uint8_t *>(data.bytes), data.length));
        if (!decoded) {
            return false;
        }
        const auto details = Pvr::describe(*decoded);
        auto *values = (__bridge NSMutableDictionary *)attributes;
        if (details.width && details.height) {
            values[(__bridge NSString *)kMDItemPixelWidth] = @(*details.width);
            values[(__bridge NSString *)kMDItemPixelHeight] = @(*details.height);
            values[(__bridge NSString *)kMDItemPixelCount] =
                @(static_cast<std::uint64_t>(*details.width) * *details.height);
        }
        if (details.bitsPerPixel.value_or(0) != 0) {
            values[(__bridge NSString *)kMDItemBitsPerSample] = @(*details.bitsPerPixel);
        }
        values[(__bridge NSString *)kMDItemCodecs] =
            @[ fromUtf8(std::string(Pvr::containerName(details.container))) ];
        auto description = details.format;
        if (details.container == Pvr::Container::DreamcastPack) {
            description = fmt::format("{} textures; {}", details.textureCount, description);
        }
        if (!description.empty()) {
            values[(__bridge NSString *)kMDItemDescription] = fromUtf8(description);
        }
        return true;
    }
}

ULONG addReference(void *instance) {
    return ++static_cast<Importer *>(instance)->referenceCount;
}

ULONG release(void *instance) {
    auto *importer = static_cast<Importer *>(instance);
    const auto count = --importer->referenceCount;
    if (count == 0) {
        CFPlugInRemoveInstanceForFactory(importer->factoryId);
        CFRelease(importer->factoryId);
        delete importer;
    }
    return count;
}

HRESULT queryInterface(void *instance, REFIID iid, LPVOID *object) {
    const auto requested = CFUUIDCreateFromUUIDBytes(kCFAllocatorDefault, iid);
    const bool supported =
        CFEqual(requested, kMDImporterInterfaceID) || CFEqual(requested, IUnknownUUID);
    CFRelease(requested);
    if (!supported) {
        *object = nullptr;
        return E_NOINTERFACE;
    }
    addReference(instance);
    *object = instance;
    return S_OK;
}

MDImporterInterfaceStruct interfaceTable = {
    nullptr, queryInterface, addReference, release, importData};

} // namespace

// Named in CFPlugInFactories of Info.plist.
extern "C" __attribute__((visibility("default"))) void *QuickPvrImporterFactory(CFAllocatorRef,
                                                                                CFUUIDRef typeId) {
    if (!CFEqual(typeId, kMDImporterTypeID)) {
        return nullptr;
    }
    const auto factoryId =
        CFUUIDCreateFromString(kCFAllocatorDefault, CFSTR("A8829733-63A3-477C-85BD-8465807A402C"));
    auto *importer = new (std::nothrow) Importer{&interfaceTable, factoryId, 1};
    if (importer == nullptr) {
        CFRelease(factoryId);
        return nullptr;
    }
    CFPlugInAddInstanceForFactory(factoryId);
    return importer;
}
