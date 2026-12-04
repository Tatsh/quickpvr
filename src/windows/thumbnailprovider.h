/**
 * @file
 * Explorer thumbnail provider for PVR textures and texture packs.
 */
#pragma once

#include <cstdint>
#include <vector>

#include <windows.h>

#include <propsys.h>
#include <thumbcache.h>

#include "module.h"

namespace QuickPvrShell {

/** Explorer thumbnails of PowerVR and Sega Dreamcast PVR textures and texture packs. */
class ThumbnailProvider final : public IInitializeWithStream, public IThumbnailProvider, ComObject {
public:
    /**
     * Get an interface of the provider. `IUnknown`, `IInitializeWithStream`, and
     * `IThumbnailProvider` are supported.
     *
     * @param iid The interface identifier.
     * @param object Receives the interface pointer, or `nullptr` when it is not supported.
     * @return `S_OK`, or `E_NOINTERFACE`.
     */
    IFACEMETHODIMP QueryInterface(REFIID iid, void **object) override;

    /**
     * Increment the reference count.
     *
     * @return The new count.
     */
    IFACEMETHODIMP_(ULONG) AddRef() override;

    /**
     * Decrement the reference count and delete the provider at zero.
     *
     * @return The new count.
     */
    IFACEMETHODIMP_(ULONG) Release() override;

    /**
     * Read the file to create a thumbnail of. The provider can be initialised once.
     *
     * @param stream The file contents.
     * @param mode Access mode of the stream, unused.
     * @return `S_OK`, `HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED)` on a second call, or the
     * readStream() error.
     */
    IFACEMETHODIMP Initialize(IStream *stream, DWORD mode) override;

    /**
     * Decode the file and scale it to fit a square, preserving its aspect ratio. A texture pack
     * becomes a contact sheet of all its textures.
     *
     * @param size Side of the square in pixels.
     * @param bitmap Receives the thumbnail. The caller is responsible for deleting it.
     * @param alphaType Receives `WTSAT_ARGB`.
     * @return `S_OK`, `E_POINTER` for a null output, `E_UNEXPECTED` before Initialize(), the
     * decodeTexture() error, or `E_OUTOFMEMORY` when the bitmap cannot be created.
     */
    IFACEMETHODIMP GetThumbnail(UINT size, HBITMAP *bitmap, WTS_ALPHATYPE *alphaType) override;

private:
    std::vector<std::uint8_t> data_;
    bool initialized_{};
};

} // namespace QuickPvrShell
