#include "postprocess.h"

#include <QPainter>
#include <algorithm>
#include <cmath>
#include <vector>

namespace artgui {
namespace {

bool opaqueColor(const QColor &color) { return color.isValid() && color.alpha() == 255; }

QPainter::CompositionMode inkComposition(InkBlend blend)
{
    switch (blend) {
    case InkBlend::Screen: return QPainter::CompositionMode_Screen;
    case InkBlend::Multiply: return QPainter::CompositionMode_Multiply;
    case InkBlend::Add: return QPainter::CompositionMode_Plus;
    case InkBlend::Normal: return QPainter::CompositionMode_SourceOver;
    case InkBlend::Overlay: return QPainter::CompositionMode_Overlay;
    case InkBlend::Difference: return QPainter::CompositionMode_Difference;
    case InkBlend::Darken: return QPainter::CompositionMode_Darken;
    case InkBlend::Lighten: return QPainter::CompositionMode_Lighten;
    }
    return QPainter::CompositionMode_SourceOver;
}

// Average premultiplied samples before recovering their straight RGB values.
// Transparent pixels contribute no color to the neighboring visible samples.
QImage sampleCells(const QImage &source, int cell)
{
    if (cell == 1) return source.convertToFormat(QImage::Format_ARGB32);
    const QSize size((source.width() + cell - 1) / cell, (source.height() + cell - 1) / cell);
    QImage grid(size, QImage::Format_ARGB32);
    if (grid.isNull()) return {};
    for (int gy = 0; gy < grid.height(); ++gy) {
        auto *target = reinterpret_cast<QRgb *>(grid.scanLine(gy));
        for (int gx = 0; gx < grid.width(); ++gx) {
            qint64 red = 0, green = 0, blue = 0, alpha = 0;
            const int xEnd = qMin((gx + 1) * cell, source.width());
            const int yEnd = qMin((gy + 1) * cell, source.height());
            for (int y = gy * cell; y < yEnd; ++y) {
                const auto *row = reinterpret_cast<const QRgb *>(source.constScanLine(y));
                for (int x = gx * cell; x < xEnd; ++x) {
                    red += qRed(row[x]); green += qGreen(row[x]); blue += qBlue(row[x]); alpha += qAlpha(row[x]);
                }
            }
            const int count = (xEnd - gx * cell) * (yEnd - gy * cell);
            target[gx] = alpha == 0 ? QRgb(0) : qRgba(qMin(255, int((red * 255 + alpha / 2) / alpha)),
                qMin(255, int((green * 255 + alpha / 2) / alpha)), qMin(255, int((blue * 255 + alpha / 2) / alpha)),
                qMax(1, int(alpha / count)));
        }
    }
    return grid;
}

QImage dither(const QImage &grid, const QSize &size, const PostprocessSettings &s)
{
    static constexpr int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    QImage quantized(grid.size(), QImage::Format_RGB32);
    if (quantized.isNull()) return {};
    const int channels = s.monochrome ? 1 : 3;
    std::vector<double> current((grid.width() + 2) * channels), next(current.size());
    for (int y = 0; y < grid.height(); ++y) {
        const auto *input = reinterpret_cast<const QRgb *>(grid.constScanLine(y));
        auto *output = reinterpret_cast<QRgb *>(quantized.scanLine(y));
        for (int x = 0; x < grid.width(); ++x) {
            const QRgb pixel = input[x];
            const std::array<double, 3> rgb{{qRed(pixel) / 255.0, qGreen(pixel) / 255.0, qBlue(pixel) / 255.0}};
            std::array<int, 3> result{};
            for (int c = 0; c < channels; ++c) {
                const double original = s.monochrome ? 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2] : rgb[c];
                const bool diffuse = s.algorithm == DitherAlgorithm::FloydSteinberg;
                const double value = original + (diffuse ? current[(x + 1) * channels + c] : 0.0);
                const double threshold = diffuse ? 0.0 : (bayer[y % 4][x % 4] + 0.5) / 16.0 - 0.5;
                const int level = std::clamp(int(std::floor(value * (s.levels - 1) + threshold + 0.5)), 0, s.levels - 1);
                result[c] = qRound(255.0 * level / (s.levels - 1));
                if (diffuse && qAlpha(pixel) > 0) {
                    const double error = value - double(level) / (s.levels - 1);
                    current[(x + 2) * channels + c] += error * 7.0 / 16.0;
                    next[x * channels + c] += error * 3.0 / 16.0;
                    next[(x + 1) * channels + c] += error * 5.0 / 16.0;
                    next[(x + 2) * channels + c] += error / 16.0;
                }
            }
            if (s.monochrome) {
                const double amount = result[0] / 255.0;
                const auto mix = [amount](int a, int b) { return qRound(a + (b - a) * amount); };
                output[x] = qRgb(mix(s.dark.red(), s.light.red()), mix(s.dark.green(), s.light.green()), mix(s.dark.blue(), s.light.blue()));
            } else output[x] = qRgb(result[0], result[1], result[2]);
        }
        current.swap(next);
        std::fill(next.begin(), next.end(), 0.0);
    }
    // Expand complete cells, including a potentially partial cell at the edge.
    QImage output(size, QImage::Format_ARGB32_Premultiplied);
    if (output.isNull()) return {};
    for (int y = 0; y < size.height(); ++y) {
        auto *row = reinterpret_cast<QRgb *>(output.scanLine(y));
        const auto *samples = reinterpret_cast<const QRgb *>(quantized.constScanLine(y / s.cellSize));
        for (int x = 0; x < size.width(); ++x) row[x] = samples[x / s.cellSize];
    }
    return output;
}

double channelAmount(QRgb pixel, int channel, ColorSeparation separation)
{
    const std::array<double, 3> rgb{{qRed(pixel) / 255.0, qGreen(pixel) / 255.0, qBlue(pixel) / 255.0}};
    if (separation == ColorSeparation::RGB) return rgb[channel];
    const double maximum = qMax(rgb[0], qMax(rgb[1], rgb[2]));
    if (channel == 3) return 1.0 - maximum;
    return maximum <= 0 ? 0.0 : (maximum - rgb[channel]) / maximum;
}

QImage colorDots(const QImage &grid, const QSize &size, const PostprocessSettings &s)
{
    QImage output(size, QImage::Format_ARGB32_Premultiplied);
    if (output.isNull()) return {};
    output.fill(s.paper);
    const int channels = s.separation == ColorSeparation::RGB ? 3 : 4;
    QPainter composite(&output);
    composite.setRenderHint(QPainter::SmoothPixmapTransform);
    composite.setCompositionMode(inkComposition(s.inkBlend));
    for (int channel = 0; channel < channels; ++channel) {
        QImage plane(size, QImage::Format_ARGB32_Premultiplied);
        if (plane.isNull()) return {};
        plane.fill(Qt::transparent);
        const QColor ink = s.inks[channel];
        if (s.cellSize == 1 && s.shape == DotShape::Square && s.tone == DotTone::Opacity && s.dotSize == 100.0) {
            // The per-pixel mode avoids millions of individual painter calls.
            for (int y = 0; y < size.height(); ++y) {
                auto *row = reinterpret_cast<QRgb *>(plane.scanLine(y));
                const auto *samples = reinterpret_cast<const QRgb *>(grid.constScanLine(y));
                for (int x = 0; x < size.width(); ++x) {
                    const int alpha = qAlpha(samples[x]) == 0 ? 0 : qRound(channelAmount(samples[x], channel, s.separation) * 255.0);
                    row[x] = qPremultiply(qRgba(ink.red(), ink.green(), ink.blue(), alpha));
                }
            }
        } else {
            QPainter painter(&plane);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            for (int y = 0; y < grid.height(); ++y) {
                const auto *samples = reinterpret_cast<const QRgb *>(grid.constScanLine(y));
                for (int x = 0; x < grid.width(); ++x) {
                    if (qAlpha(samples[x]) == 0) continue;
                    const double amount = channelAmount(samples[x], channel, s.separation);
                    if (amount <= 0) continue;
                    QColor color = ink;
                    double diameter = s.cellSize * s.dotSize / 100.0;
                    if (s.tone == DotTone::Opacity) color.setAlpha(qRound(amount * 255.0));
                    else diameter *= std::sqrt(amount * (s.shape == DotShape::Circle ? 4.0 / 3.14159265358979323846 : 1.0));
                    const QPointF center(x * s.cellSize + qMin(s.cellSize, size.width() - x * s.cellSize) / 2.0,
                                         y * s.cellSize + qMin(s.cellSize, size.height() - y * s.cellSize) / 2.0);
                    const QRectF dot(center.x() - diameter / 2, center.y() - diameter / 2, diameter, diameter);
                    painter.setBrush(color);
                    if (s.shape == DotShape::Circle) painter.drawEllipse(dot);
                    else painter.drawRect(dot);
                }
            }
        }
        composite.drawImage(s.offsets[channel], plane);
    }
    return output;
}

} // namespace

bool validPostprocess(const PostprocessSettings &s)
{
    if (int(s.kind) < 0 || int(s.kind) > 1 || s.cellSize < 1 || s.cellSize > 128 ||
        int(s.algorithm) < 0 || int(s.algorithm) > 1 || s.levels < 2 || s.levels > 16 ||
        int(s.separation) < 0 || int(s.separation) > 1 || int(s.shape) < 0 || int(s.shape) > 1 ||
        int(s.tone) < 0 || int(s.tone) > 1 || int(s.inkBlend) < 0 || int(s.inkBlend) > 7 ||
        !std::isfinite(s.dotSize) || s.dotSize < 10 || s.dotSize > 200 ||
        !opaqueColor(s.dark) || !opaqueColor(s.light) || !opaqueColor(s.paper)) return false;
    for (int i = 0; i < 4; ++i) {
        if (!opaqueColor(s.inks[i]) || !std::isfinite(s.offsets[i].x()) || !std::isfinite(s.offsets[i].y()) ||
            qAbs(s.offsets[i].x()) > 1024 || qAbs(s.offsets[i].y()) > 1024) return false;
    }
    return true;
}

void setColorSeparation(PostprocessSettings &s, ColorSeparation separation)
{
    s.separation = separation;
    if (separation == ColorSeparation::RGB) {
        s.inks = {{Qt::red, Qt::green, Qt::blue, Qt::black}};
        s.paper = Qt::black;
        s.inkBlend = InkBlend::Screen;
    } else {
        s.inks = {{Qt::cyan, Qt::magenta, Qt::yellow, Qt::black}};
        s.paper = Qt::white;
        s.inkBlend = InkBlend::Multiply;
    }
}

QImage renderPostprocess(const QImage &source, const PostprocessSettings &s)
{
    if (source.isNull() || !validPostprocess(s)) return {};
    const QImage input = source.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const QImage grid = sampleCells(input, s.cellSize);
    if (grid.isNull()) return {};
    QImage output = s.kind == PostprocessKind::Dither ? dither(grid, input.size(), s) : colorDots(grid, input.size(), s);
    if (output.isNull()) return {};
    for (int y = 0; y < input.height(); ++y) {
        const auto *original = reinterpret_cast<const QRgb *>(input.constScanLine(y));
        auto *row = reinterpret_cast<QRgb *>(output.scanLine(y));
        for (int x = 0; x < input.width(); ++x)
            row[x] = qPremultiply(qRgba(qRed(row[x]), qGreen(row[x]), qBlue(row[x]), qAlpha(original[x])));
    }
    output.setDotsPerMeterX(source.dotsPerMeterX());
    output.setDotsPerMeterY(source.dotsPerMeterY());
    return output;
}

} // namespace artgui
