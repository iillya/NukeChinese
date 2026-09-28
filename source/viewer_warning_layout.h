#pragma once

#include <QtGui/QFontMetrics>
#include <QtGui/QImage>
#include <QtGui/QPainter>

// Fit translated text inside the temporary Viewer warning image. The host
// allocated this image and its clip for the Latin source text, whose ink can
// have different vertical bounds from the translated CJK glyphs.
namespace NukeViewerWarningLayout {
inline QPoint fit(QPainter& painter, const QImage& image, QPoint anchor,
                  const QString& text) {
    if (text.isEmpty() || image.isNull()) return anchor;
    bool invertible = false;
    const QTransform inverse = painter.deviceTransform().inverted(&invertible);
    if (!invertible) return anchor;
    const QRectF bounds = inverse.mapRect(QRectF(0, 0, image.width(), image.height()));
    if (bounds.width() < 4 || bounds.height() < 4) return anchor;

    // The warning image is text-only. Replace a source-font clip with its full
    // image bounds while this draw call is saved; the caller restores it after.
    painter.setClipRect(bounds, Qt::ReplaceClip);
    const QRectF space = bounds.adjusted(1, 1, -1, -1);
    QFont font = painter.font();
    int pixels = font.pixelSize();
    if (pixels < 1 && font.pointSizeF() > 0)
        pixels = qRound(font.pointSizeF() * image.logicalDpiY() / 72.0);
    QRectF ink = QFontMetricsF(font, &image).tightBoundingRect(text);
    while (pixels > 1 && (ink.width() > space.width() || ink.height() > space.height())) {
        font.setPixelSize(--pixels);
        painter.setFont(font);
        ink = QFontMetricsF(font, &image).tightBoundingRect(text);
    }
    if (ink.width() > space.width() || ink.height() > space.height()) return anchor;
    const qreal x = qBound(space.left() - ink.left(), qreal(anchor.x()),
                           space.right() - ink.right());
    const qreal y = qBound(space.top() - ink.top(), qreal(anchor.y()),
                           space.bottom() - ink.bottom());
    return QPoint(qRound(x), qRound(y));
}
}  // namespace NukeViewerWarningLayout
