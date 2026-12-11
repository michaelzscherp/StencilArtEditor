#pragma once

#include "document.h"
#include <QTransform>

namespace artgui {

QImage renderLayer(const Layer &layer);
QTransform layerTransform(const Layer &layer);
QImage renderDocument(const DocumentState &document);
void applyPostprocessLayer(QImage &composite, const Layer &layer);
void compositeLayer(QPainter &painter, const Layer &layer, const QImage &localImage,
                    const QSize &canvasSize, const QTransform &placement);
// scale < 1 renders a reduced-resolution guide (e.g. for interactive previews);
// draw it stretched over the canvas rectangle.
QImage renderStencilOverlay(const QSize &canvasSize, const QVector<CompositionMask> &masks, double scale = 1.0);

} // namespace artgui
