#pragma once

#include "layer.h"
#include "mask.h"
#include "history.h"

#include <QObject>
#include <QUndoStack>
#include <QVector>
#include <functional>

namespace artgui {

// History is the editable process. Layers (bottom to top) and active masks are
// rebuilt from it, independently of scene items and widgets.
struct DocumentState {
    QSize canvasSize = QSize(1200, 800);
    QVector<Layer> layers;
    QUuid selectedId;
    QVector<CompositionMask> masks;
    QUuid selectedMaskId;
    QVector<HistoryEntry> history;
    QUuid selectedStepId;
    bool editableHistory = true;
    bool historyRecovered = false;
    double physicalWidthMm = 0.0;
};

class StateCommand;

class Document : public QObject {
    Q_OBJECT
public:
    explicit Document(QObject *parent = nullptr);

    const DocumentState &state() const { return m_state; }
    const Layer *selectedLayer() const;
    QUndoStack *undoStack() { return &m_undo; }
    void selectLayer(const QUuid &id);
    void reset(const DocumentState &state = DocumentState{});
    void addImage(const QImage &image, const QString &name);
    void addGradient(GradientKind kind = GradientKind::Linear);
    void addColorFill(const QColor &color = Qt::white);
    void addPassepartout();
    void addPostprocess(PostprocessKind kind = PostprocessKind::Dither);
    bool resizeCanvas(const QSize &size, bool scaleArtwork = true);
    void duplicateSelected();
    void removeSelected();
    void moveSelected(int direction);
    void editSelected(const QString &description, const std::function<void(Layer &)> &edit);
    void setLayerVisible(const QUuid &id, bool visible);
    const CompositionMask *selectedMask() const;
    void selectMask(const QUuid &id);
    void addMask(PatternKind kind = PatternKind::Stripes);
    void duplicateMask();
    void removeMask();
    void editMask(const QString &description, const std::function<void(CompositionMask &)> &edit);
    void setMaskEnabled(const QUuid &id, bool enabled);
    void applyStencilsToSelectedLayer();
    void setPhysicalWidthMm(double width);
    const HistoryEntry *selectedStep() const;
    void selectHistoryStep(const QUuid &id);
    bool moveHistoryStep(const QUuid &id, int destination);
    bool removeHistoryStep(const QUuid &id);
    void duplicateHistoryStep();

signals:
    void changed();
    void selectionChanged();
    void maskSelectionChanged();
    void historySelectionChanged();
    void operationRejected(const QString &message);

private:
    friend class StateCommand;
    void apply(const DocumentState &state);
    bool commit(const QString &description, DocumentState next);
    int selectedIndex() const;
    int selectedMaskIndex() const;
    int paintStepIndex(const QUuid &id) const;
    int maskStepIndex(const QUuid &id) const;
    void addPaint(GradientKind kind, const QColor &color);
    DocumentState m_state;
    QUndoStack m_undo;
};

} // namespace artgui
