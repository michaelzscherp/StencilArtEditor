#pragma once

#include "layer.h"

namespace artgui {

QPointF gradientPoint(const Layer &layer, const QPointF &normalized);
void resetGradientPlacement(Layer &layer);
void migrateLegacyGradient(Layer &layer, const QColor &first, const QColor &second, qreal angle);
bool validGradient(const Layer &layer);
QColor gradientColorAt(const QGradientStops &stops, qreal position);
QGradientStops resampleGradient(const QGradientStops &stops, int count);

} // namespace artgui
