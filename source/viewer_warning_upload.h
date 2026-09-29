#pragma once

#include <QtCore/QPointer>
#include <QtCore/QObject>
#include <QtGui/QImage>
#include <algorithm>
#include <cstring>
#include <deque>
#include <utility>

// The Viewer uploads reviewed text masks at texel boundaries. A leading guard
// row moves nearest-neighbour samples into their intended row, without changing
// the host's QImage, quad, node data, or OpenGL state. Only freshly observed,
// byte-identical RGBA masks may enter this path.
namespace NukeViewerWarningUpload {
class PendingMasks final {
    struct Mask {
        QPointer<QObject> context;
        QPointer<QObject> surface;
        QImage pixels;
        quint64 created = 0;
    };
    std::deque<Mask> masks_;
    static constexpr size_t kLimit = 8;
    static constexpr quint64 kLifetimeMs = 250;

    void prune(quint64 now) {
        masks_.erase(std::remove_if(masks_.begin(), masks_.end(), [now](const Mask& mask) {
            return !mask.context || !mask.surface || now < mask.created || now - mask.created > kLifetimeMs;
        }), masks_.end());
    }

public:
    void clear() { masks_.clear(); }
    size_t size() const { return masks_.size(); }
    void expire(quint64 now) { prune(now); }

    bool remember(QObject* context, QObject* surface, const QImage& image, quint64 now) {
        prune(now);
        if (!context || !surface || image.format() != QImage::Format_RGBA8888 ||
            image.devicePixelRatio() != 1 || image.width() < 1 || image.width() > 4096 ||
            image.height() < 2 || image.height() > 64 || image.bytesPerLine() != image.width() * 4)
            return false;
        for (int x = 0; x < image.width(); ++x)
            if (image.constScanLine(0)[x * 4 + 3] != 0 ||
                image.constScanLine(image.height() - 1)[x * 4 + 3] != 0) return false;
        // The caller's painter is still active. Own a snapshot so subsequent
        // host painting/detaching cannot alter what we authorize for upload.
        QImage snapshot = image.copy();
        if (snapshot.isNull()) return false;
        if (masks_.size() == kLimit) masks_.pop_front();
        masks_.push_back({context, surface, std::move(snapshot), now});
        return true;
    }

    QImage take(QObject* context, QObject* surface, int width, int height,
                const void* bytes, quint64 now) {
        prune(now);
        if (!context || !surface || !bytes) return {};
        for (auto it = masks_.begin(); it != masks_.end(); ++it) {
            const QImage& image = it->pixels;
            if (it->context != context || it->surface != surface ||
                image.width() != width || image.height() != height ||
                std::memcmp(image.constBits(), bytes, size_t(image.sizeInBytes())) != 0)
                continue;
            QImage result(width, height + 1, QImage::Format_RGBA8888);
            if (!result.isNull()) {
                // Preserve the edge value in the extra row. The observed
                // Viewer texture uses CLAMP_TO_EDGE; all original rows remain
                // byte-identical after shifting them down by one.
                std::memcpy(result.bits(), image.constScanLine(height - 1), size_t(image.bytesPerLine()));
                std::memcpy(result.scanLine(1), image.constBits(), size_t(image.sizeInBytes()));
            }
            masks_.erase(it); // A token can authorize only one upload.
            return result;
        }
        return {};
    }
};
} // namespace NukeViewerWarningUpload
