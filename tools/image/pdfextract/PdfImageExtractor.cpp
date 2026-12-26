#include "PdfImageExtractor.h"
#include "util/CoreUtils.h"
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QBuffer>
#include <QSet>
#include <algorithm>
#include <cstring>
#include <limits>

// MuPDF C headers
extern "C" {
#include <mupdf/fitz.h>
#include <mupdf/pdf.h>
}

namespace pdfextract {
namespace {

constexpr int MaxImageDimension = 16384;
constexpr qint64 MaxImageBytes = 128LL * 1024 * 1024;

struct ContextGuard {
    fz_context* ctx = nullptr;
    ContextGuard() {
        ctx = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
    }
    ~ContextGuard() {
        if (ctx) {
            fz_drop_context(ctx);
        }
    }
    [[nodiscard]] fz_context* get() const { return ctx; }
    operator fz_context*() const { return ctx; }
};

enum class XObjectKind { Skip, Image, Form };

bool tryPageResources(fz_context* ctx, pdf_page* page, pdf_obj*& outResources) {
    pdf_obj* resources = nullptr;
    fz_var(resources);
    fz_try(ctx) {
        resources = pdf_page_resources(ctx, page);
    }
    fz_catch(ctx) {
        return false;
    }
    outResources = resources;
    return true;
}

bool tryFormResources(fz_context* ctx, pdf_obj* form, pdf_obj*& outResources) {
    pdf_obj* resources = nullptr;
    fz_var(resources);
    fz_try(ctx) {
        resources = pdf_dict_get(ctx, form, PDF_NAME(Resources));
    }
    fz_catch(ctx) {
        return false;
    }
    outResources = resources;
    return true;
}

bool tryXObjectDict(fz_context* ctx, pdf_obj* resources, pdf_obj*& outDict, int& outCount) {
    pdf_obj* objects = nullptr;
    int count = 0;
    fz_var(objects);
    fz_var(count);
    fz_try(ctx) {
        objects = pdf_dict_get(ctx, resources, PDF_NAME(XObject));
        if (pdf_is_dict(ctx, objects)) {
            count = pdf_dict_len(ctx, objects);
        } else {
            objects = nullptr;
        }
    }
    fz_catch(ctx) {
        return false;
    }
    outDict = objects;
    outCount = count;
    return true;
}

bool tryInspectXObject(fz_context* ctx, pdf_obj* dict, int index, XObjectKind& outKind, pdf_obj*& outObj) {
    XObjectKind kind = XObjectKind::Skip;
    pdf_obj* resultObj = nullptr;
    fz_var(kind);
    fz_var(resultObj);
    fz_try(ctx) {
        pdf_obj* obj = pdf_dict_get_val(ctx, dict, index);
        if (pdf_is_dict(ctx, obj)) {
            pdf_obj* type = pdf_dict_get(ctx, obj, PDF_NAME(Subtype));
            if (pdf_name_eq(ctx, type, PDF_NAME(Image))) {
                kind = XObjectKind::Image;
                resultObj = obj;
            } else if (pdf_name_eq(ctx, type, PDF_NAME(Form))) {
                pdf_obj* form = pdf_resolve_indirect_chain(ctx, obj);
                if (form) {
                    kind = XObjectKind::Form;
                    resultObj = form;
                }
            }
        }
    }
    fz_catch(ctx) {
        return false;
    }
    outKind = kind;
    outObj = resultObj;
    return true;
}

QList<pdf_obj*> pageImages(fz_context* ctx, pdf_page* page, const Cancellation& cancel) {
    struct Frame {
        pdf_obj* objects;
        int index;
        int count;
    };
    QList<pdf_obj*> images;
    QList<Frame> frames;
    QSet<pdf_obj*> visitedForms;
    const auto pushResources = [&](pdf_obj* resources) -> bool {
        pdf_obj* objects = nullptr;
        int count = 0;
        if (!tryXObjectDict(ctx, resources, objects, count)) return false;
        if (objects && count > 0) frames.append(Frame{objects, 0, count});
        return true;
    };

    pdf_obj* rootResources = nullptr;
    if (!tryPageResources(ctx, page, rootResources)) return images;
    if (!pushResources(rootResources)) return images;

    while (!frames.isEmpty() && !(cancel && cancel->load())) {
        auto& frame = frames.last();
        if (frame.index == frame.count) {
            frames.removeLast();
            continue;
        }

        const int idx = frame.index++;
        XObjectKind kind = XObjectKind::Skip;
        pdf_obj* obj = nullptr;
        if (!tryInspectXObject(ctx, frame.objects, idx, kind, obj)) {
            // Preserve entries already collected from this page.
            break;
        }
        if (kind == XObjectKind::Image) {
            images.append(obj);
        } else if (kind == XObjectKind::Form && obj && !visitedForms.contains(obj)) {
            visitedForms.insert(obj);
            pdf_obj* formResources = nullptr;
            if (!tryFormResources(ctx, obj, formResources) || !pushResources(formResources)) {
                break;
            }
        }
    }
    return images;
}

QImage pixmapToQImage(fz_context* ctx, fz_pixmap* pix, fz_pixmap* maskPix = nullptr) {
    if (!ctx || !pix || pix->w <= 0 || pix->h <= 0 ||
        pix->w > MaxImageDimension || pix->h > MaxImageDimension || !pix->samples) {
        return {};
    }

    fz_pixmap* rgbPix = nullptr;
    bool freeRgbPix = false;
    fz_var(rgbPix);
    fz_var(freeRgbPix);

    // Convert CMYK or other non-RGB colorspaces to standard RGB
    if (pix->colorspace && pix->colorspace != fz_device_rgb(ctx) && pix->colorspace != fz_device_gray(ctx)) {
        fz_try(ctx) {
            rgbPix = fz_convert_pixmap(ctx, pix, fz_device_rgb(ctx), nullptr, nullptr, fz_default_color_params, 1);
            freeRgbPix = true;
        }
        fz_catch(ctx) {
            rgbPix = nullptr;
            freeRgbPix = false;
        }
    } else {
        rgbPix = pix;
    }

    if (!rgbPix) {
        return {};
    }

    QImage result;
    const int w = rgbPix->w;
    const int h = rgbPix->h;
    const int n = rgbPix->n;
    const int stride = rgbPix->stride;
    const unsigned char* samples = rgbPix->samples;

    const bool applyMask = maskPix && !rgbPix->alpha && maskPix->samples &&
                           maskPix->w == w && maskPix->h == h && maskPix->n == 1 && maskPix->stride > 0;

    if (w > 0 && h > 0 && w <= MaxImageDimension && h <= MaxImageDimension &&
        stride > 0 && samples && static_cast<qint64>(h) * stride <= MaxImageBytes) {
        if (applyMask && (n == 3 || n == 1)) {
            if (static_cast<qint64>(w) * h <= MaxImageBytes / 4) {
                QImage tmp(w, h, QImage::Format_RGBA8888);
                if (!tmp.isNull()) {
                    for (int y = 0; y < h; ++y) {
                        const unsigned char* src = samples + static_cast<qsizetype>(y) * stride;
                        const unsigned char* msrc = maskPix->samples + static_cast<qsizetype>(y) * maskPix->stride;
                        unsigned char* dst = tmp.scanLine(y);
                        if (n == 3) {
                            for (int x = 0; x < w; ++x) {
                                dst[x * 4 + 0] = src[x * 3 + 0];
                                dst[x * 4 + 1] = src[x * 3 + 1];
                                dst[x * 4 + 2] = src[x * 3 + 2];
                                dst[x * 4 + 3] = msrc[x];
                            }
                        } else {
                            for (int x = 0; x < w; ++x) {
                                const unsigned char g = src[x];
                                dst[x * 4 + 0] = g;
                                dst[x * 4 + 1] = g;
                                dst[x * 4 + 2] = g;
                                dst[x * 4 + 3] = msrc[x];
                            }
                        }
                    }
                    result = tmp;
                }
            }
        } else if (n == 4 && rgbPix->alpha) {
            const QImage view(samples, w, h, stride, QImage::Format_RGBA8888_Premultiplied);
            if (!view.isNull()) result = view.copy();
        } else if (n == 3) {
            const QImage view(samples, w, h, stride, QImage::Format_RGB888);
            if (!view.isNull()) result = view.copy();
        } else if (n == 1) {
            const QImage view(samples, w, h, stride, QImage::Format_Grayscale8);
            if (!view.isNull()) result = view.copy();
        } else if (n == 2 && rgbPix->alpha) {
            // Gray + Alpha (MuPDF pixmaps use premultiplied alpha)
            QImage tmp(w, h, QImage::Format_ARGB32_Premultiplied);
            if (!tmp.isNull()) {
                for (int y = 0; y < h; ++y) {
                    const unsigned char* src = samples + static_cast<qsizetype>(y) * stride;
                    auto* dst = reinterpret_cast<QRgb*>(tmp.scanLine(y));
                    for (int x = 0; x < w; ++x) {
                        const unsigned char g = src[x * 2];
                        const unsigned char a = src[x * 2 + 1];
                        dst[x] = qRgba(g, g, g, a);
                    }
                }
                result = tmp;
            }
        }
    }

    if (freeRgbPix && rgbPix) {
        fz_drop_pixmap(ctx, rgbPix);
    }

    if (result.isNull()) {
        return {};
    }
    return result;
}

QImage loadImage(fz_context* ctx, pdf_document* doc, pdf_obj* obj,
                 int* targetWidth = nullptr, int* targetHeight = nullptr) {
    if (targetWidth && targetHeight) {
        if (*targetWidth <= 0 || *targetHeight <= 0 ||
            *targetWidth > MaxImageDimension || *targetHeight > MaxImageDimension) {
            return {};
        }
    }

    fz_image* image = nullptr;
    fz_pixmap* pixmap = nullptr;
    fz_pixmap* maskPixmap = nullptr;
    fz_var(image);
    fz_var(pixmap);
    fz_var(maskPixmap);

    fz_try(ctx) {
        image = pdf_load_image(ctx, doc, obj);
        if (image) {
            if (!targetWidth && !targetHeight) {
                const int w = image->w;
                const int h = image->h;
                const int channels = std::max(1, static_cast<int>(image->n));
                if (w <= 0 || h <= 0 || w > MaxImageDimension || h > MaxImageDimension ||
                    static_cast<qint64>(w) * h > MaxImageBytes / channels) {
                    fz_drop_image(ctx, image);
                    image = nullptr;
                }
            }
            if (image) {
                pixmap = fz_get_pixmap_from_image(ctx, image, nullptr, nullptr, targetWidth, targetHeight);
                if (pixmap && !pixmap->alpha && image->mask &&
                    image->mask->w > 0 && image->mask->h > 0 &&
                    image->mask->w <= MaxImageDimension && image->mask->h <= MaxImageDimension) {
                    int mw = pixmap->w;
                    int mh = pixmap->h;
                    maskPixmap = fz_get_pixmap_mask_from_image(
                        ctx, image->mask, nullptr, nullptr, &mw, &mh, image->mask->imagemask ? 0 : 1);
                    if (maskPixmap && (maskPixmap->w != pixmap->w || maskPixmap->h != pixmap->h)) {
                        fz_pixmap* scaled = fz_scale_pixmap(ctx, maskPixmap, 0.0f, 0.0f,
                                                            static_cast<float>(pixmap->w),
                                                            static_cast<float>(pixmap->h), nullptr);
                        fz_drop_pixmap(ctx, maskPixmap);
                        maskPixmap = scaled;
                    }
                }
            }
        }
    }
    fz_catch(ctx) {
        fz_drop_pixmap(ctx, maskPixmap);
        fz_drop_pixmap(ctx, pixmap);
        fz_drop_image(ctx, image);
        return {};
    }

    if (!pixmap) {
        fz_drop_pixmap(ctx, maskPixmap);
        fz_drop_image(ctx, image);
        return {};
    }

    const QImage result = pixmapToQImage(ctx, pixmap, maskPixmap);
    fz_drop_pixmap(ctx, maskPixmap);
    fz_drop_pixmap(ctx, pixmap);
    fz_drop_image(ctx, image);
    return result;
}

int directJpegColorComponents(fz_context* ctx, pdf_obj* obj) {
    pdf_obj* cs = pdf_dict_get(ctx, obj, PDF_NAME(ColorSpace));
    if (!cs || pdf_is_null(ctx, cs)) return 0;
    if (pdf_is_array(ctx, cs) && pdf_array_len(ctx, cs) == 1) {
        cs = pdf_array_get(ctx, cs, 0);
    }
    if (pdf_name_eq(ctx, cs, PDF_NAME(DeviceRGB))) return 3;
    if (pdf_name_eq(ctx, cs, PDF_NAME(DeviceGray))) return 1;
    if (pdf_is_array(ctx, cs) && pdf_array_len(ctx, cs) == 2 &&
        pdf_name_eq(ctx, pdf_array_get(ctx, cs, 0), PDF_NAME(ICCBased))) {
        pdf_obj* profile = pdf_array_get(ctx, cs, 1);
        if (pdf_is_stream(ctx, profile)) {
            const int n = pdf_to_int(ctx, pdf_dict_get(ctx, profile, PDF_NAME(N)));
            if (n == 1 || n == 3) return n;
        }
    }
    return 0;
}

bool hasDefaultDecode(fz_context* ctx, pdf_obj* obj, int components) {
    pdf_obj* decode = pdf_dict_get(ctx, obj, PDF_NAME(Decode));
    if (!decode || pdf_is_null(ctx, decode)) return true;
    if (!pdf_is_array(ctx, decode) || pdf_array_len(ctx, decode) != components * 2) return false;
    for (int i = 0; i < components; ++i) {
        if (pdf_to_real(ctx, pdf_array_get(ctx, decode, i * 2)) != 0.0f ||
            pdf_to_real(ctx, pdf_array_get(ctx, decode, i * 2 + 1)) != 1.0f) {
            return false;
        }
    }
    return true;
}

bool canCopyDirectJpeg(fz_context* ctx, pdf_obj* obj) {
    const int w = pdf_to_int(ctx, pdf_dict_get(ctx, obj, PDF_NAME(Width)));
    const int h = pdf_to_int(ctx, pdf_dict_get(ctx, obj, PDF_NAME(Height)));
    if (w <= 0 || h <= 0 || w > MaxImageDimension || h > MaxImageDimension) return false;

    if (pdf_to_bool(ctx, pdf_dict_get(ctx, obj, PDF_NAME(ImageMask)))) return false;

    pdf_obj* smask = pdf_dict_get(ctx, obj, PDF_NAME(SMask));
    if (smask && !pdf_is_null(ctx, smask)) return false;

    pdf_obj* mask = pdf_dict_get(ctx, obj, PDF_NAME(Mask));
    if (mask && !pdf_is_null(ctx, mask)) return false;

    if (pdf_to_int(ctx, pdf_dict_get(ctx, obj, PDF_NAME(SMaskInData))) != 0) return false;

    pdf_obj* bpc = pdf_dict_get(ctx, obj, PDF_NAME(BitsPerComponent));
    if (bpc && !pdf_is_null(ctx, bpc) && pdf_to_int(ctx, bpc) != 8) return false;

    pdf_obj* filter = pdf_dict_get(ctx, obj, PDF_NAME(Filter));
    if (pdf_is_array(ctx, filter) && pdf_array_len(ctx, filter) == 1) {
        filter = pdf_array_get(ctx, filter, 0);
    }
    if (!pdf_name_eq(ctx, filter, PDF_NAME(DCTDecode))) return false;

    const int components = directJpegColorComponents(ctx, obj);
    if (components == 0) return false;

    return hasDefaultDecode(ctx, obj, components);
}

QByteArray loadDirectJpeg(fz_context* ctx, pdf_obj* obj) {
    fz_stream* stm = nullptr;
    fz_buffer* buffer = nullptr;
    fz_var(stm);
    fz_var(buffer);

    fz_try(ctx) {
        if (canCopyDirectJpeg(ctx, obj)) {
            stm = pdf_open_raw_stream(ctx, obj);
            const size_t maxBytes = static_cast<size_t>(std::min<qint64>(
                MaxImageBytes, static_cast<qint64>(std::numeric_limits<qsizetype>::max())));
            buffer = fz_new_buffer(ctx, 4096);
            unsigned char chunk[65536];
            size_t total = 0;
            while (true) {
                const size_t want = std::min<size_t>(sizeof(chunk), (maxBytes - total) + 1);
                const size_t got = fz_read(ctx, stm, chunk, want);
                if (got == 0) break;
                total += got;
                if (total > maxBytes) {
                    fz_drop_buffer(ctx, buffer);
                    buffer = nullptr;
                    break;
                }
                fz_append_data(ctx, buffer, chunk, got);
            }
            fz_drop_stream(ctx, stm);
            stm = nullptr;
        }
    }
    fz_catch(ctx) {
        fz_drop_stream(ctx, stm);
        fz_drop_buffer(ctx, buffer);
        return {};
    }
    if (!buffer) return {};

    QByteArray result;
    unsigned char* data = nullptr;
    const size_t size = fz_buffer_storage(ctx, buffer, &data);
    if (data && size >= 3 && size <= static_cast<size_t>(MaxImageBytes) &&
        size <= static_cast<size_t>(std::numeric_limits<qsizetype>::max()) &&
        data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF) {
        result = QByteArray(reinterpret_cast<const char*>(data), static_cast<qsizetype>(size));
    }
    fz_drop_buffer(ctx, buffer);
    return result;
}

QByteArray extractObjectBytes(fz_context* ctx, pdf_document* doc, pdf_obj* obj, QString& outExtension) {
    outExtension = QStringLiteral("png");
    QByteArray bytes = loadDirectJpeg(ctx, obj);
    if (!bytes.isEmpty()) {
        outExtension = QStringLiteral("jpg");
        return bytes;
    }

    const QImage image = loadImage(ctx, doc, obj);
    QBuffer buffer(&bytes);
    if (image.isNull() || !buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) {
        return QByteArray{};
    }
    return bytes;
}

template <typename Result, typename Read>
Result readPageImage(const QString& path, int pageNumber, int objectIndex,
                     const Cancellation& cancel, Read read) {
    if (pageNumber < 1 || objectIndex < 0 || (cancel && cancel->load())) return {};

    ContextGuard guard;
    fz_context* ctx = guard.get();
    if (!ctx) return {};

    const QByteArray pathUtf8 = path.toUtf8();
    pdf_document* doc = nullptr;
    pdf_page* page = nullptr;
    fz_var(doc);
    fz_var(page);
    fz_try(ctx) {
        doc = pdf_open_document(ctx, pathUtf8.constData());
        page = pdf_load_page(ctx, doc, pageNumber - 1);
    }
    fz_catch(ctx) {
        pdf_drop_document(ctx, doc);
        return {};
    }

    Result result;
    if (page) {
        const auto images = pageImages(ctx, page, cancel);
        if (objectIndex < images.size() && !(cancel && cancel->load())) {
            result = read(ctx, doc, images[objectIndex]);
        }
    }
    pdf_drop_page(ctx, page);
    pdf_drop_document(ctx, doc);
    return result;
}

ImageFormat detectFormat(fz_context* ctx, pdf_obj* imageObj, const char*& formatName) {
    pdf_obj* filter = pdf_dict_get(ctx, imageObj, PDF_NAME(Filter));
    formatName = "PNG";

    if (!filter) {
        return ImageFormat::RawBitmap;
    }

    if (pdf_is_name(ctx, filter)) {
        const char* name = pdf_to_name(ctx, filter);
        if (std::strcmp(name, "DCTDecode") == 0) {
            formatName = "JPEG";
            return ImageFormat::Jpeg;
        }
        if (std::strcmp(name, "JPXDecode") == 0) {
            formatName = "JPEG2000";
            return ImageFormat::Jpeg;
        }
        if (std::strcmp(name, "CCITTFaxDecode") == 0 || std::strcmp(name, "JBIG2Decode") == 0) {
            formatName = "TIFF";
            return ImageFormat::Tiff;
        }
        if (std::strcmp(name, "FlateDecode") == 0 || std::strcmp(name, "LZWDecode") == 0) {
            formatName = "PNG";
            return ImageFormat::Png;
        }
    } else if (pdf_is_array(ctx, filter)) {
        const int len = pdf_array_len(ctx, filter);
        for (int i = 0; i < len; ++i) {
            pdf_obj* item = pdf_array_get(ctx, filter, i);
            if (pdf_is_name(ctx, item)) {
                const char* name = pdf_to_name(ctx, item);
                if (std::strcmp(name, "DCTDecode") == 0) {
                    formatName = "JPEG";
                    return ImageFormat::Jpeg;
                }
            }
        }
    }

    return ImageFormat::Unknown;
}

bool loadImageMetadata(fz_context* ctx, pdf_obj* obj, ImageEntry& entry) {
    bool isMask = false;
    int width = 0;
    int height = 0;
    ImageFormat format = ImageFormat::Unknown;
    const char* formatName = "PNG";
    fz_var(isMask);
    fz_var(width);
    fz_var(height);
    fz_var(format);
    fz_var(formatName);

    fz_try(ctx) {
        isMask = pdf_to_bool(ctx, pdf_dict_get(ctx, obj, PDF_NAME(ImageMask))) != 0;
        width = pdf_to_int(ctx, pdf_dict_get(ctx, obj, PDF_NAME(Width)));
        height = pdf_to_int(ctx, pdf_dict_get(ctx, obj, PDF_NAME(Height)));
        format = detectFormat(ctx, obj, formatName);
    }
    fz_catch(ctx) {
        return false;
    }

    if (width <= 0 || height <= 0 ||
        width > MaxImageDimension || height > MaxImageDimension) {
        return false;
    }
    const auto pixels = static_cast<qint64>(width) * height;
    const int bytesPerPixel = format == ImageFormat::Jpeg ? 1 : 3;
    if (pixels > MaxImageBytes / bytesPerPixel) return false;
    entry.isMask = isMask;
    entry.width = width;
    entry.height = height;
    entry.format = format;
    entry.formatName = QString::fromLatin1(formatName);
    entry.byteSize = pixels * bytesPerPixel;
    return true;
}

} // namespace

bool PdfImageExtractor::isPdfFile(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray header = file.read(1024);
    return header.contains("%PDF-");
}

ScanResult PdfImageExtractor::scan(const QString& path,
                                   const ScanOptions& options,
                                   const Cancellation& cancel,
                                   const ProgressCallback& progress) {
    ScanResult result;
    result.filePath = path;

    if (cancel && cancel->load()) {
        result.cancelled = true;
        return result;
    }

    if (!QFile::exists(path)) {
        result.error = QStringLiteral("File does not exist.");
        return result;
    }

    ContextGuard guard;
    fz_context* ctx = guard.get();
    if (!ctx) {
        result.error = QStringLiteral("Failed to initialize PDF engine context.");
        return result;
    }

    pdf_document* doc = nullptr;
    const QByteArray pathUtf8 = path.toUtf8();
    fz_var(doc);

    fz_try(ctx) {
        doc = pdf_open_document(ctx, pathUtf8.constData());
    }
    fz_catch(ctx) {
        result.error = QString::fromUtf8(fz_caught_message(ctx));
        return result;
    }

    if (!doc) {
        result.error = QStringLiteral("Could not parse PDF document.");
        return result;
    }

    int pageCount = 0;
    fz_var(pageCount);
    fz_try(ctx) {
        pageCount = pdf_count_pages(ctx, doc);
    }
    fz_catch(ctx) {
        result.error = QString::fromUtf8(fz_caught_message(ctx));
        pdf_drop_document(ctx, doc);
        return result;
    }

    result.pageCount = pageCount;
    const int maxPages = std::clamp(options.maxPages, 1, MaxScanPages);
    const int maxImages = std::clamp(options.maxImages, 1, MaxImages);
    const int scanPageCount = std::min(pageCount, maxPages);
    if (pageCount > maxPages) {
        result.truncated = true;
        result.warning = QStringLiteral("Scan stopped at page limit (%1 of %2 pages).").arg(maxPages).arg(pageCount);
    }

    int nextId = 1;
    bool hitImageLimit = false;

    for (int p = 0; p < scanPageCount; ++p) {
        if (cancel && cancel->load()) {
            result.cancelled = true;
            pdf_drop_document(ctx, doc);
            return result;
        }

        if (progress) {
            progress(p + 1, scanPageCount, QStringLiteral("Scanning page %1 of %2...").arg(p + 1).arg(scanPageCount));
        }

        pdf_page* page = nullptr;
        fz_var(page);
        fz_try(ctx) {
            page = pdf_load_page(ctx, doc, p);
        }
        fz_catch(ctx) {
            continue;
        }
        if (!page) continue;

        const auto images = pageImages(ctx, page, cancel);
        for (int index = 0; index < images.size(); ++index) {
            if (cancel && cancel->load()) break;

            pdf_obj* obj = images[index];
            ImageEntry entry;
            if (!loadImageMetadata(ctx, obj, entry)) continue;
            if ((entry.isMask && !options.includeMasks) ||
                entry.width < options.minWidth || entry.height < options.minHeight) continue;

            if (result.images.size() >= maxImages) {
                result.truncated = true;
                result.warning = QStringLiteral("Scan stopped at image limit (%1 images).").arg(maxImages);
                hitImageLimit = true;
                break;
            }

            const int maxDim = std::max(1, options.thumbnailMaxDim);
            QSize thumbSize(entry.width, entry.height);
            if (thumbSize.width() > maxDim || thumbSize.height() > maxDim) {
                thumbSize.scale(maxDim, maxDim, Qt::KeepAspectRatio);
            }
            int thumbW = std::max(1, thumbSize.width());
            int thumbH = std::max(1, thumbSize.height());
            entry.thumbnail = loadImage(ctx, doc, obj, &thumbW, &thumbH);
            entry.id = nextId++;
            entry.pageNumber = p + 1;
            entry.objectIndex = index;
            result.images.append(entry);
        }

        pdf_drop_page(ctx, page);
        if (cancel && cancel->load()) {
            result.cancelled = true;
            break;
        }
        if (hitImageLimit) {
            break;
        }
    }

    pdf_drop_document(ctx, doc);
    return result;
}

QImage PdfImageExtractor::extractFullImage(const QString& path,
                                          const int pageNumber,
                                          const int objectIndex,
                                          const Cancellation& cancel) {
    return readPageImage<QImage>(path, pageNumber, objectIndex, cancel,
        [](fz_context* ctx, pdf_document* doc, pdf_obj* obj) {
            return loadImage(ctx, doc, obj);
        });
}

QByteArray PdfImageExtractor::extractImageBytes(const QString& path,
                                               const int pageNumber,
                                               const int objectIndex,
                                               QString& outExtension,
                                               const Cancellation& cancel) {
    outExtension = QStringLiteral("png");
    return readPageImage<QByteArray>(path, pageNumber, objectIndex, cancel,
        [&](fz_context* ctx, pdf_document* doc, pdf_obj* obj) {
            return extractObjectBytes(ctx, doc, obj, outExtension);
        });
}

bool PdfImageExtractor::saveNewFile(const QString& destinationPath, const QByteArray& data, QString& error) {
    QString ioError;
    const auto status = toolbox::saveBytesNewOnly(destinationPath, data, &ioError);
    if (status == toolbox::SaveBytesStatus::Saved) return true;
    if (status == toolbox::SaveBytesStatus::AlreadyExists) {
        error = QStringLiteral("Destination file already exists. Overwrite is not permitted.");
    } else if (status == toolbox::SaveBytesStatus::OpenFailed) {
        error = QStringLiteral("Could not create destination file: %1").arg(ioError);
    } else {
        error = QStringLiteral("Failed to write complete data to file.");
    }
    return false;
}

ExtractionResult PdfImageExtractor::exportImages(const QString& path,
                                                 const QList<ImageEntry>& entries,
                                                 const QString& targetDir,
                                                 const Cancellation& cancel,
                                                 const ProgressCallback& progress) {
    ExtractionResult result;
    result.targetDir = targetDir;

    if (cancel && cancel->load()) {
        result.cancelled = true;
        return result;
    }

    QDir dir(targetDir);
    if (!dir.exists() && !dir.mkpath(QStringLiteral("."))) {
        result.error = QStringLiteral("Output directory could not be created.");
        return result;
    }

    int total = 0;
    for (const auto& entry : entries) {
        if (entry.selected) ++total;
    }
    if (total == 0) {
        return result;
    }

    ContextGuard guard;
    fz_context* ctx = guard.get();
    if (!ctx) {
        result.error = QStringLiteral("Failed to initialize PDF engine context.");
        return result;
    }

    pdf_document* doc = nullptr;
    const QByteArray pathUtf8 = path.toUtf8();
    fz_var(doc);
    fz_try(ctx) {
        doc = pdf_open_document(ctx, pathUtf8.constData());
    }
    fz_catch(ctx) {
        result.error = QString::fromUtf8(fz_caught_message(ctx));
        return result;
    }
    if (!doc) {
        result.error = QStringLiteral("Could not parse PDF document.");
        return result;
    }

    const QFileInfo pdfInfo(path);
    const QString baseName = pdfInfo.completeBaseName();
    int current = 0;
    int cachedPageNumber = -1;
    pdf_page* cachedPage = nullptr;
    QList<pdf_obj*> cachedImages;

    for (const auto& entry : entries) {
        if (!entry.selected) continue;

        if (cancel && cancel->load()) {
            result.cancelled = true;
            break;
        }

        ++current;
        if (progress) {
            progress(current, total, QStringLiteral("Exporting image %1 of %2...").arg(current).arg(total));
        }

        if (entry.pageNumber != cachedPageNumber) {
            if (cachedPage) {
                pdf_drop_page(ctx, cachedPage);
                cachedPage = nullptr;
            }
            cachedImages.clear();
            cachedPageNumber = entry.pageNumber;
            if (entry.pageNumber >= 1) {
                fz_var(cachedPage);
                fz_try(ctx) {
                    cachedPage = pdf_load_page(ctx, doc, entry.pageNumber - 1);
                }
                fz_catch(ctx) {
                    cachedPage = nullptr;
                }
                if (cachedPage) {
                    cachedImages = pageImages(ctx, cachedPage, cancel);
                }
            }
        }

        if (cancel && cancel->load()) {
            result.cancelled = true;
            break;
        }

        QString extension;
        QByteArray bytes;
        if (cachedPage && entry.objectIndex >= 0 && entry.objectIndex < cachedImages.size()) {
            bytes = extractObjectBytes(ctx, doc, cachedImages[entry.objectIndex], extension);
        }
        if (bytes.isEmpty()) {
            ++result.failedCount;
            continue;
        }

        // Construct unique non-conflicting filename: baseName_p{page}_{id}.ext
        QString outFileName = QStringLiteral("%1_p%2_%3.%4")
                                  .arg(baseName)
                                  .arg(entry.pageNumber)
                                  .arg(entry.id, 3, 10, QLatin1Char('0'))
                                  .arg(extension);
        QString outPath = dir.filePath(outFileName);

        // If file exists, add numeric suffix
        int suffix = 1;
        while (QFile::exists(outPath)) {
            outFileName = QStringLiteral("%1_p%2_%3_(%4).%5")
                              .arg(baseName)
                              .arg(entry.pageNumber)
                              .arg(entry.id, 3, 10, QLatin1Char('0'))
                              .arg(suffix++)
                              .arg(extension);
            outPath = dir.filePath(outFileName);
        }

        QString writeError;
        if (saveNewFile(outPath, bytes, writeError)) {
            ++result.exportedCount;
            result.exportedPaths.append(outPath);
        } else {
            ++result.failedCount;
        }
    }

    if (cachedPage) {
        pdf_drop_page(ctx, cachedPage);
    }
    pdf_drop_document(ctx, doc);
    return result;
}

} // namespace pdfextract
