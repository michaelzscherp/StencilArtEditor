#pragma once

#include "document.h"

#include <QGraphicsView>
#include <QHash>

namespace artgui {

class LayerItem;

class CanvasView : public QGraphicsView {
    Q_OBJECT
public:
    explicit CanvasView(Document *document, QWidget *parent = nullptr);
    ~CanvasView() override;
    void fitCanvas();
    void setGradientEditing(bool enabled);
    void setStencilDistortEditing(bool enabled);
    void setShowStencilOverlay(bool enabled);

signals:
    void imagesDropped(const QStringList &paths);

protected:
    void drawBackground(QPainter *painter, const QRectF &rect) override;
    void drawForeground(QPainter *painter, const QRectF &rect) override;
    void wheelEvent(QWheelEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    const Layer *selectedPaintLayer() const;
    void synchronize();
    void synchronizeSelection();
    void cancelGradientDrag();
    void updateGradientPreview(const QPoint &position);
    void updateViewportCursor();
    // Corner pin tool: the stencil step selected in the history is distorted
    // by dragging the corners of its sheet. Only the guide overlay is previewed
    // while dragging; the document changes once, on release (one undo step).
    const CompositionMask *distortTarget() const;
    int distortHandleAt(const QPoint &position) const;
    void updateDistortPreview(const QPoint &position);
    void cancelDistortDrag();
    void renderDistortOverlay();
    Document *m_document;
    QGraphicsScene *m_scene;
    QHash<QUuid, LayerItem *> m_items;
    bool m_synchronizing = false;
    bool m_gradientEditing = false;
    bool m_gradientDragging = false;
    enum class GradientHandle { Start, End, ColorStop };
    GradientHandle m_gradientHandle = GradientHandle::End;
    int m_gradientStop = -1;
    Layer m_gradientPreview;
    Layer m_gradientBefore;
    QPoint m_gradientPressPosition;
    bool m_distortEditing = false;
    bool m_distortDragging = false;
    int m_distortCorner = -1;
    CompositionMask m_distortPreview;
    QPoint m_distortPressPosition;
    bool m_distortOverlayPending = false;
    bool m_showStencilOverlay = true;
    QImage m_stencilOverlay;
};

} // namespace artgui
