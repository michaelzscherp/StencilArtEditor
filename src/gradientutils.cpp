#include "gradientutils.h"

#include <QLineF>
#include <QtMath>
#include <algorithm>
#include <cmath>

namespace artgui {

QPointF gradientPoint(const Layer &layer, const QPointF &normalized)
{
    return {normalized.x() * layer.size.width(), normalized.y() * layer.size.height()};
}

void resetGradientPlacement(Layer &layer)
{
    if (layer.gradient == GradientKind::Radial) {
        layer.gradientStart = {0.5, 0.5};
        const qreal radius = qMax(layer.size.width(), layer.size.height()) / 2.0;
        layer.gradientEnd = {0.5 + radius / qMax(1, layer.size.width()), 0.5};
    } else {
        layer.gradientStart = {0.0, 0.5};
        layer.gradientEnd = {1.0, 0.5};
    }
}

void migrateLegacyGradient(Layer &layer, const QColor &first, const QColor &second, qreal angle)
{
    layer.colorStops = {{0.0, first}, {1.0, second}};
    resetGradientPlacement(layer);
    if (layer.gradient == GradientKind::Radial)
        return;
    const qreal radians = qDegreesToRadians(angle);
    const QPointF direction(qCos(radians), qSin(radians));
    const qreal extent = (qAbs(direction.x()) * layer.size.width() +
                          qAbs(direction.y()) * layer.size.height()) / 2.0;
    const QPointF center(layer.size.width() / 2.0, layer.size.height() / 2.0);
    const auto normalize = [&layer](const QPointF &point) {
        return QPointF(point.x() / layer.size.width(), point.y() / layer.size.height());
    };
    layer.gradientStart = normalize(center - direction * extent);
    layer.gradientEnd = normalize(center + direction * extent);
}

bool validGradient(const Layer &layer)
{
    if (int(layer.gradient) < 0 || int(layer.gradient) > int(GradientKind::Solid)) return false;
    if (layer.colorStops.size() < 2 || layer.colorStops.size() > 32 ||
        layer.colorStops.first().first != 0.0 || layer.colorStops.last().first != 1.0)
        return false;
    qreal previous = -1;
    for (const auto &stop : layer.colorStops) {
        if (!std::isfinite(stop.first) || stop.first < 0 || stop.first > 1 ||
            stop.first <= previous || !stop.second.isValid())
            return false;
        previous = stop.first;
    }
    for (const auto &point : {layer.gradientStart, layer.gradientEnd}) {
        if (!std::isfinite(point.x()) || !std::isfinite(point.y()) ||
            qAbs(point.x()) > 32768 || qAbs(point.y()) > 32768)
            return false;
    }
    return QLineF(gradientPoint(layer, layer.gradientStart),
                  gradientPoint(layer, layer.gradientEnd)).length() >= 0.001;
}

QColor gradientColorAt(const QGradientStops &stops, qreal position)
{
    if (stops.isEmpty())
        return Qt::transparent;
    if (position <= stops.first().first)
        return stops.first().second;
    if (position >= stops.last().first)
        return stops.last().second;
    for (int i = 1; i < stops.size(); ++i) {
        if (position > stops[i].first)
            continue;
        if (position == stops[i].first)
            return stops[i].second;
        const auto &left = stops[i - 1];
        const auto &right = stops[i];
        const qreal fraction = (position - left.first) / (right.first - left.first);
        const auto mix = [fraction](qreal a, qreal b) { return a + (b - a) * fraction; };
        const qreal alpha = mix(left.second.alphaF(), right.second.alphaF());
        if (alpha <= 0)
            return Qt::transparent;
        const auto channel = [&](qreal a, qreal b) {
            return qBound(0.0, mix(a * left.second.alphaF(), b * right.second.alphaF()) / alpha, 1.0);
        };
        // Use the same 8-bit colors exposed by the editor and project format,
        // so adding/resampling colors survives a save/load without changes.
        return QColor(qRound(channel(left.second.redF(), right.second.redF()) * 255.0),
                       qRound(channel(left.second.greenF(), right.second.greenF()) * 255.0),
                       qRound(channel(left.second.blueF(), right.second.blueF()) * 255.0), qRound(alpha * 255.0));
    }
    return stops.last().second;
}

QGradientStops resampleGradient(const QGradientStops &stops, int count)
{
    QGradientStops result;
    count = std::clamp(count, 2, 32);
    for (int i = 0; i < count; ++i) {
        const qreal position = qreal(i) / (count - 1);
        result.append({position, gradientColorAt(stops, position)});
    }
    return result;
}

} // namespace artgui
