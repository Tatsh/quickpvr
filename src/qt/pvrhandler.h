/**
 * @file
 * Image reader of the Qt image format plugin.
 */
#pragma once

#include <QImageIOHandler>

/** Reads PowerVR and Sega Dreamcast PVR textures for `QImageReader`. */
class PvrHandler : public QImageIOHandler {
public:
    /**
     * Whether the data at the current position of the device is a PVR texture. When it is, the
     * format is set to `pvr`.
     *
     * @return `true` when the data is a PVR texture.
     */
    bool canRead() const override;

    /**
     * Decode the rest of the device. A texture pack becomes a contact sheet of all its textures.
     * Headerless PVRTC is decoded only from a file with the `.pvr` extension.
     *
     * @param image Receives the image in `QImage::Format_RGBA8888`.
     * @return `true` on success. On failure, a warning describing the reason is logged.
     */
    bool read(QImage *image) override;

    /**
     * Whether the data at the current position of @p device is a PVR texture. The position is not
     * moved.
     *
     * @param device The device to inspect.
     * @return `true` when the data is a PVR texture, and `false` for a null device.
     */
    static bool canRead(QIODevice *device);
};
