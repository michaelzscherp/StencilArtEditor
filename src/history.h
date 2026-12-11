#pragma once

#include "layer.h"
#include <QStringList>

namespace artgui {

struct DocumentState;

enum class HistoryKind { StencilPlaced, StencilEdited, StencilLifted, LayerAdded,
                         LayerEdited, LayerRemoved, LayerReordered };

struct HistoryEntry {
    QUuid id = QUuid::createUuid();
    HistoryKind kind = HistoryKind::StencilPlaced;
    QString title;
    QSize canvasSize;
    QVector<CompositionMask> stencils;
    bool hasPaint = false;
    // Paint source for this operation. QImages share their pixel storage.
    Layer paint;
    bool imageStencil = false;
    bool recovered = false;
    QStringList layerOrder;
    // Retained clips from imported/older artwork are independent of tape steps.
    QVector<CapturedStencil> fixedStencils;
    QTransform captureTransform;
    bool useActiveStencils = true;
};

void recoverHistory(DocumentState &state);
void prepareEditableHistory(DocumentState &state);
bool replayHistory(DocumentState &state, QString *error = nullptr);
QString processStepTitle(const HistoryEntry &entry);
bool sameCapturedStencils(const QVector<CapturedStencil> &a, const QVector<CapturedStencil> &b);
QString historyEntryText(const HistoryEntry &entry, double physicalWidthMm);
QString buildRecipe(const DocumentState &state);
bool effectiveStencil(const CapturedStencil &stencil, const Layer &layer,
                      const QSize &canvas, PatternSettings *pattern);
int layerCreationStep(const DocumentState &state, const QUuid &id);
int stencilPlacementStep(const DocumentState &state, const QUuid &id);
int stencilCaptureStep(const DocumentState &state, const Layer &layer, int captureIndex);
QString historyStepLabel(int step);
QString layerStencilSummary(const DocumentState &state, const Layer &layer, bool includeSettings = true);
QString stencilUseSummary(const DocumentState &state, const CompositionMask &stencil);
QString nextGradientSummary(const DocumentState &state);

} // namespace artgui
