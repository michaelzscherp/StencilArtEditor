#include "renderer.h"
#include "gradientutils.h"

#include <QLinearGradient>
#include <QLineF>
#include <QPainterPath>
#include <QRadialGradient>
#include <QtMath>

#include <algorithm>
#include <thread>
#include <vector>

namespace artgui {
namespace {

// Runs rowFunction(y) for every row, split into contiguous bands across the
// hardware threads. Rows must be independent (each writes only its own scanline).
template<typename RowFunction>
void parallelRows(int height, const RowFunction &rowFunction)
{
    const int threads = std::clamp(int(std::thread::hardware_concurrency()), 1, std::max(1, height / 16));
    if (threads <= 1) {
        for (int y = 0; y < height; ++y)
            rowFunction(y);
        return;
    }
    std::vector<std::thread> workers;
    workers.reserve(threads - 1);
    const auto band = [&rowFunction, height, threads](int index) {
        for (int y = height * index / threads; y < height * (index + 1) / threads; ++y)
            rowFunction(y);
    };
    for (int index = 1; index < threads; ++index)
        workers.emplace_back(band, index);
    band(0);
    for (auto &worker : workers)
        worker.join();
}

void applyPattern(QImage &image, const PatternSettings &pattern, const QSize &patternSize,
                   const QTransform &imageToPattern = QTransform{})
{
    if (pattern.kind == PatternKind::None || !validPattern(pattern))
        return;
    // A scaled image pixel covers more (or less) of the pattern; filter over it.
    const double pixelSize = std::sqrt(std::abs(imageToPattern.m11() * imageToPattern.m22() -
                                                imageToPattern.m12() * imageToPattern.m21()));
    const PatternSampler sampler(pattern, patternSize.width(), patternSize.height(),
                                 pixelSize > 0 ? pixelSize : 1.0);
    const bool aligned = imageToPattern.isIdentity();
    // bits() detaches (copy-on-write) once, here; calling scanLine() from the
    // worker threads would race on that implicit-sharing check.
    uchar *bits = image.bits();
    const qsizetype bytesPerLine = image.bytesPerLine();
    parallelRows(image.height(), [&](int y) {
        auto *row = reinterpret_cast<QRgb *>(bits + y * bytesPerLine);
        for (int x = 0; x < image.width(); ++x) {
            const QRgb pixel = row[x];
            if (pixel == 0)
                continue;
            const QPointF point = aligned ? QPointF(x + 0.5, y + 0.5) :
                                           imageToPattern.map(QPointF(x + 0.5, y + 0.5));
            const int alpha = qRound(sampler.coverage(point.x(), point.y()) * 255.0);
            if (alpha == 255)
                continue;
            // Preserve premultiplied channels when multiplying coverage.
            row[x] = qRgba((qRed(pixel) * alpha + 127) / 255,
                           (qGreen(pixel) * alpha + 127) / 255,
                           (qBlue(pixel) * alpha + 127) / 255,
                           (qAlpha(pixel) * alpha + 127) / 255);
        }
    });
}

} // namespace

QPainter::CompositionMode compositionMode(BlendMode mode)
{
    switch (mode) {
    case BlendMode::Multiply: return QPainter::CompositionMode_Multiply;
    case BlendMode::Screen: return QPainter::CompositionMode_Screen;
    case BlendMode::Overlay: return QPainter::CompositionMode_Overlay;
    case BlendMode::Normal: return QPainter::CompositionMode_SourceOver;
    }
    return QPainter::CompositionMode_SourceOver;
}

QImage renderLayer(const Layer &layer)
{
    if (layer.kind == LayerKind::Postprocess) return {};
    QImage output(layer.size, QImage::Format_ARGB32_Premultiplied);
    if (output.isNull())
        return output;
    output.fill(Qt::transparent);
    QPainter painter(&output);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRectF bounds(QPointF(0, 0), QSizeF(layer.size));
    if (layer.kind == LayerKind::Passepartout) {
        QPainterPath border;
        border.setFillRule(Qt::OddEvenFill);
        border.addRect(bounds);
        border.addRect(bounds.marginsRemoved(layer.passepartoutMargins));
        painter.fillPath(border, layer.passepartoutColor);
    } else if (layer.kind == LayerKind::Image) {
        painter.drawImage(bounds, layer.image);
    } else if (layer.gradient == GradientKind::Solid) {
        painter.fillRect(bounds, layer.colorStops.first().second);
    } else if (layer.gradient == GradientKind::Radial) {
        const auto center = gradientPoint(layer, layer.gradientStart);
        const qreal radius = QLineF(center, gradientPoint(layer, layer.gradientEnd)).length();
        QRadialGradient gradient(center, qMax(0.001, radius));
        gradient.setStops(layer.colorStops);
        painter.fillRect(bounds, gradient);
    } else {
        QLinearGradient gradient(gradientPoint(layer, layer.gradientStart),
                                 gradientPoint(layer, layer.gradientEnd));
        gradient.setStops(layer.colorStops);
        painter.fillRect(bounds, gradient);
    }
    if (!layer.mask.isNull()) {
        painter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        painter.drawImage(bounds, layer.mask);
    }
    painter.end();
    applyPattern(output, layer.pattern, layer.size);
    return output;
}

QTransform layerTransform(const Layer &layer)
{
    const QPointF center(layer.size.width() / 2.0, layer.size.height() / 2.0);
    QTransform transform;
    transform.translate(layer.position.x() + center.x(), layer.position.y() + center.y());
    transform.rotate(layer.rotation);
    transform.scale(layer.scale, layer.scale);
    transform.translate(-center.x(), -center.y());
    return transform;
}

QImage renderDocument(const DocumentState &document)
{
    QImage output(document.canvasSize, QImage::Format_ARGB32_Premultiplied);
    if (output.isNull())
        return output;
    if (document.physicalWidthMm > 0) {
        const int dotsPerMeter = qRound(qBound(1.0, document.canvasSize.width() * 1000.0 / document.physicalWidthMm, 1e9));
        output.setDotsPerMeterX(dotsPerMeter);
        output.setDotsPerMeterY(dotsPerMeter);
    }
    output.fill(Qt::transparent);
    QPainter painter(&output);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    for (const auto &layer : document.layers) {
        if (!layer.visible || layer.opacity <= 0)
            continue;
        if (layer.kind == LayerKind::Postprocess) {
            painter.end();
            applyPostprocessLayer(output, layer);
            painter.begin(&output);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
        } else compositeLayer(painter, layer, renderLayer(layer), document.canvasSize, layerTransform(layer));
    }
    painter.end();
    return output;
}

void applyPostprocessLayer(QImage &composite, const Layer &layer)
{
    if (!layer.visible || layer.opacity <= 0 || composite.isNull()) return;
    const QImage processed = renderPostprocess(composite, layer.postprocess);
    if (processed.isNull()) return;
    if (layer.opacity == 1.0 && layer.blend == BlendMode::Normal) {
        composite = processed;
        return;
    }
    // Blend the processed colors while retaining the input alpha exactly.
    // Source-over would incorrectly increase opacity at translucent edges.
    for (int y = 0; y < composite.height(); ++y) {
        auto *row = reinterpret_cast<QRgb *>(composite.scanLine(y));
        const auto *effect = reinterpret_cast<const QRgb *>(processed.constScanLine(y));
        for (int x = 0; x < composite.width(); ++x) {
            const int alpha = qAlpha(row[x]);
            if (alpha == 0) continue;
            const QRgb base = qUnpremultiply(row[x]), color = qUnpremultiply(effect[x]);
            const auto mix = [&layer](int a, int b) {
                const double background = a / 255.0, foreground = b / 255.0;
                double blended = foreground;
                switch (layer.blend) {
                case BlendMode::Normal: break;
                case BlendMode::Multiply: blended = background * foreground; break;
                case BlendMode::Screen: blended = 1.0 - (1.0 - background) * (1.0 - foreground); break;
                case BlendMode::Overlay: blended = background < 0.5 ? 2 * background * foreground :
                    1.0 - 2 * (1.0 - background) * (1.0 - foreground); break;
                }
                return qBound(0, qRound(a + (blended * 255.0 - a) * layer.opacity), 255);
            };
            row[x] = qPremultiply(qRgba(mix(qRed(base), qRed(color)), mix(qGreen(base), qGreen(color)),
                                       mix(qBlue(base), qBlue(color)), alpha));
        }
    }
}

void compositeLayer(QPainter &painter, const Layer &layer, const QImage &localImage,
                    const QSize &canvasSize, const QTransform &placement)
{
    if (!layer.visible || layer.opacity <= 0)
        return;
    painter.save();
    painter.setOpacity(layer.opacity);
    painter.setCompositionMode(compositionMode(layer.blend));
    if (layer.paintedStencils.isEmpty()) {
        painter.setTransform(placement);
        painter.drawImage(QPointF(0, 0), localImage);
    } else {
        QImage paint(canvasSize, QImage::Format_ARGB32_Premultiplied);
        paint.fill(Qt::transparent);
        QPainter layerPainter(&paint);
        layerPainter.setRenderHint(QPainter::SmoothPixmapTransform);
        layerPainter.setTransform(placement);
        layerPainter.drawImage(QPointF(0, 0), localImage);
        layerPainter.end();
        for (const auto &stencil : layer.paintedStencils) {
            const QTransform canvasToCapture = placement.inverted() * stencil.layerToCanvas;
            applyPattern(paint, stencil.pattern, stencil.canvasSize, canvasToCapture);
        }
        painter.resetTransform();
        painter.drawImage(QPointF(0, 0), paint);
    }
    painter.restore();
}

QImage renderStencilOverlay(const QSize &canvasSize, const QVector<CompositionMask> &masks, double scale)
{
    bool active = false;
    for (const auto &mask : masks)
        if (mask.enabled)
            active = true;
    if (!active)
        return {};
    scale = std::clamp(scale, 1e-3, 1.0);
    const QSize size(std::max(1, int(std::ceil(canvasSize.width() * scale))),
                     std::max(1, int(std::ceil(canvasSize.height() * scale))));
    QImage overlay(size, QImage::Format_ARGB32_Premultiplied);
    overlay.fill(Qt::white);
    // Sample at canvas positions; reduced-resolution previews filter wider.
    const QTransform overlayToCanvas = QTransform::fromScale(qreal(canvasSize.width()) / size.width(),
                                                             qreal(canvasSize.height()) / size.height());
    for (const auto &mask : masks)
        if (mask.enabled)
            applyPattern(overlay, mask.pattern, canvasSize, overlayToCanvas);
    // The gray guide represents protected areas. It is never exported.
    for (int y = 0; y < overlay.height(); ++y) {
        auto *row = reinterpret_cast<QRgb *>(overlay.scanLine(y));
        for (int x = 0; x < overlay.width(); ++x) {
            const int alpha = (255 - qAlpha(row[x])) * 150 / 255;
            const int gray = 70 * alpha / 255;
            row[x] = qRgba(gray, gray, gray, alpha);
        }
    }
    return overlay;
}

} // namespace artgui
