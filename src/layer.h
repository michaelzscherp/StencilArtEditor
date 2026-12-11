#pragma once

#include "pattern.h"
#include "mask.h"
#include "postprocess.h"

#include <QColor>
#include <QImage>
#include <QMarginsF>
#include <QPainter>
#include <QPointF>
#include <QSize>
#include <QString>
#include <QUuid>
#include <QVector>

namespace artgui {

enum class LayerKind { Image, Gradient, Passepartout, Postprocess };
enum class GradientKind { Linear, Radial, Solid };
enum class BlendMode { Normal, Multiply, Screen, Overlay };

// Document coordinates are output pixels. Masks use their alpha channel and
// stretch to the layer's local bounds; white/black RGB values have no effect.
struct Layer {
    QUuid id = QUuid::createUuid();
    QString name;
    LayerKind kind = LayerKind::Gradient;
    QSize size;
    QImage image;
    QImage mask;
    PatternSettings pattern;
    QVector<CapturedStencil> paintedStencils;
    bool visible = true;
    qreal opacity = 1.0;
    QPointF position;
    qreal scale = 1.0;
    qreal rotation = 0.0;
    BlendMode blend = BlendMode::Normal;
    GradientKind gradient = GradientKind::Linear;
    QGradientStops colorStops{{0.0, QColor("#ff746c")}, {1.0, QColor("#6756dd")}};
    // Normalized layer-local coordinates. The radial start is its center;
    // the distance to the end defines its radius.
    QPointF gradientStart{0.0, 0.5};
    QPointF gradientEnd{1.0, 0.5};
    QMarginsF passepartoutMargins;
    QColor passepartoutColor = Qt::white;
    PostprocessSettings postprocess;
};

inline bool validPassepartout(const Layer &layer)
{
    if (layer.kind != LayerKind::Passepartout) return true;
    const auto &m = layer.passepartoutMargins;
    for (qreal value : {m.left(), m.top(), m.right(), m.bottom()})
        if (!std::isfinite(value) || value < 0) return false;
    return layer.passepartoutColor.isValid() &&
           m.left() + m.right() <= layer.size.width() - 1 &&
           m.top() + m.bottom() <= layer.size.height() - 1;
}

QPainter::CompositionMode compositionMode(BlendMode mode);

} // namespace artgui
