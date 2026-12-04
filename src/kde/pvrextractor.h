/**
 * @file
 * KFileMetaData extractor for PVR textures and texture packs.
 */
#pragma once

#include <KFileMetaData/ExtractorPlugin>

/**
 * File metadata of PowerVR and Sega Dreamcast PVR textures and texture packs, for the Details tab
 * of Dolphin and for Baloo: dimensions, pixel format, bit depth, container, and texture count.
 */
class PvrExtractor : public KFileMetaData::ExtractorPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID kfilemetadata_extractor_iid FILE "pvrextractor.json")
    Q_INTERFACES(KFileMetaData::ExtractorPlugin)

public:
    /**
     * Create the extractor. KFileMetaData creates it through the plugin loader.
     *
     * @param parent Parent object.
     */
    explicit PvrExtractor(QObject *parent = nullptr);

    /**
     * MIME types this extractor reads.
     *
     * @return `image/x-pvr`.
     */
    QStringList mimetypes() const override;

    /**
     * Add the type and, when metadata is requested, the properties of a file. Files larger than
     * 256 MiB and files that do not decode receive only the image type.
     *
     * @param result Identifies the file and receives the properties.
     */
    void extract(KFileMetaData::ExtractionResult *result) override;
};
