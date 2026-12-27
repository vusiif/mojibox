#pragma once
#include <atomic>
#include "ExifTypes.h"
#include <QByteArray>
#include <QString>
#include <QPair>

namespace exif_tool {

class ExifEngine {
public:
    // Parse EXIF, GPS, camera and metadata from image file
    static ExifMetadata parse(const QString& filePath);

    // Parse EXIF from raw image data
    static ExifMetadata parseData(const QByteArray& data, const QString& filePath = QString());

    // Losslessly strip all EXIF, XMP, IPTC, ICC, and privacy metadata.
    // Of the EXIF data only the orientation stays, so that the picture is not shown turned.
    static StripResult strip(const QString& inputPath, const QString& outputPath);

    // Strip metadata from in-memory byte buffer
    static QPair<QByteArray, QStringList> stripData(const QByteArray& inputData, const QString& format);

    // Batch strip a list of files into a target directory. After a cancel the list ends with
    // the last file that was handled.
    static QList<StripResult> batchStrip(const QStringList& filePaths, const QString& outputDir,
                                         const std::atomic_bool* cancel = nullptr, std::atomic_int* handled = nullptr);
};

} // namespace exif_tool
