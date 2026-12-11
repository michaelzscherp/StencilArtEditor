#pragma once

#include "pattern.h"
#include <QString>
#include <QUuid>
#include <QSize>
#include <QTransform>

namespace artgui {

// Tape over the canvas between placement and lift steps. Replaying the sequence
// updates paint protection when those steps or their settings change.
struct CompositionMask {
    QUuid id = QUuid::createUuid();
    QString name;
    PatternSettings pattern;
    bool enabled = true;

    CompositionMask() { pattern.kind = PatternKind::Stripes; }
};

struct CapturedStencil {
    PatternSettings pattern;
    QSize canvasSize;
    // Records where this paint layer was when the stencil was used. Coverage
    // subsequently follows layer transforms without moving the active stencil.
    QTransform layerToCanvas;
    QUuid sourceId{};
    QString name{};
};

} // namespace artgui
