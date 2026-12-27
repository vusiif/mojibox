#pragma once

#include <QImage>
#include <QPixmap>
#include <QSize>
#include <QString>

namespace image_common {

constexpr qint64 DefaultMaxInputPixels = 25'000'000;

enum class SaveStatus {
    Saved,
    AlreadyExists,
    Failed
};

/// Decodes an image from disk with EXIF auto-transform enabled, rejecting images whose pixel count exceeds maxPixels.
QImage loadImageWithCap(const QString& path, QString* errorOut = nullptr, qint64 maxPixels = DefaultMaxInputPixels);

/// Writes image to path exclusively with QIODevice::NewOnly so existing files are never overwritten.
SaveStatus saveImageNewOnly(const QImage& image, const QString& path, const char* format = nullptr);

/// Decodes and scales an image preview to fit within maxSize while preserving aspect ratio.
QPixmap loadScaledPreview(const QString& path, const QSize& maxSize);
// The same for a thread other than that of the windows.
QImage loadScaledImage(const QString& path, const QSize& maxSize);

/// Scales image to cover size and keeps its middle part. Only what will be visible is scaled, however long the image is.
QImage scaledToCover(const QImage& image, const QSize& size);

} // namespace image_common
