/**
 * @file
 * Qt image format plugin for PVR textures.
 */
#pragma once

#include <QImageIOPlugin>

/** Qt image format plugin for PowerVR and Sega Dreamcast PVR textures (format `pvr`). */
class PvrPlugin : public QImageIOPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QImageIOHandlerFactoryInterface_iid FILE "pvr.json")

public:
    /**
     * What the plugin can do with a device or format.
     *
     * @param device The device to inspect when @p format is empty. It must be open.
     * @param format The requested format, or an empty array to detect it from @p device.
     * @return `CanRead` for the format `pvr` or for a device whose data is a PVR texture. Otherwise
     * no capabilities.
     */
    Capabilities capabilities(QIODevice *device, const QByteArray &format) const override;

    /**
     * Create a handler that reads from a device.
     *
     * @param device The device to read from.
     * @param format The format to set on the handler.
     * @return A new PvrHandler. The caller is responsible for deleting it.
     */
    QImageIOHandler *create(QIODevice *device, const QByteArray &format = {}) const override;
};
