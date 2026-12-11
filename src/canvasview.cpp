#include "canvasview.h"
#include "renderer.h"
#include "gradientutils.h"

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QGraphicsObject>
#include <QGraphicsScene>
#include <QGraphicsSceneMouseEvent>
#include <QMimeData>
#include <QMouseEvent>
#include <QLineF>
#include <QKeyEvent>
#include <QPixmap>
#include <QPainterPath>
#include <QSet>
#include <QTimer>
#include <QUrl>
#include <QWheelEvent>

namespace artgui {

class LayerItem : public QGraphicsObject {
public:
    LayerItem(Document *document, const Layer &layer)
        : m_document(document), m_id(layer.id)
    {
        setFlags(ItemIsSelectable | ItemIsMovable);
        setCursor(Qt::OpenHandCursor);
        updateLayer(layer);
    }

    QRectF boundingRect() const override { return QRectF(QPointF(0, 0), m_image.size()); }
    QPainterPath shape() const override { return m_shape; }
    const QImage &image() const { return m_image; }

    void updateLayer(const Layer &layer)
    {
        prepareGeometryChange();
        m_image = renderLayer(layer);
        m_shape = QPainterPath{};
        m_shape.setFillRule(Qt::OddEvenFill);
        m_shape.addRect(boundingRect());
        if (layer.kind == LayerKind::Passepartout)
            m_shape.addRect(boundingRect().marginsRemoved(layer.passepartoutMargins));
        setTransformOriginPoint(layer.size.width() / 2.0, layer.size.height() / 2.0);
        setPos(layer.position);
        setScale(layer.scale);
        setRotation(layer.rotation);
        setOpacity(layer.opacity);
        setVisible(layer.visible);
        update();
    }

    // The view composites cached layer images onto a transparent surface.
    // Scene items provide transforms/hit testing without blending against the
    // checkerboard, which would make preview and export disagree.
    void paint(QPainter *, const QStyleOptionGraphicsItem *, QWidget *) override {}

protected:
    void mousePressEvent(QGraphicsSceneMouseEvent *event) override
    {
        m_startPosition = pos();
        m_document->selectLayer(m_id);
        setCursor(Qt::ClosedHandCursor);
        QGraphicsObject::mousePressEvent(event);
    }

    void mouseReleaseEvent(QGraphicsSceneMouseEvent *event) override
    {
        QGraphicsObject::mouseReleaseEvent(event);
        setCursor(Qt::OpenHandCursor);
        if (pos() == m_startPosition)
            return;
        const QPointF position(qBound(-1000000.0, pos().x(), 1000000.0),
                               qBound(-1000000.0, pos().y(), 1000000.0));
        // Updating existing scene items is safe during a mouse event; do not
        // delete/recreate the item currently handling the event.
        m_document->selectLayer(m_id);
        m_document->editSelected(QObject::tr("Move layer"),
                                [position](Layer &layer) { layer.position = position; });
    }

private:
    Document *m_document;
    QUuid m_id;
    QImage m_image;
    QPainterPath m_shape;
    QPointF m_startPosition;
};

CanvasView::CanvasView(Document *document, QWidget *parent)
    : QGraphicsView(parent), m_document(document), m_scene(new QGraphicsScene(this))
{
    setScene(m_scene);
    setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    setViewportUpdateMode(FullViewportUpdate);
    setTransformationAnchor(AnchorUnderMouse);
    setAcceptDrops(true);
    setDragMode(NoDrag);
    connect(document, &Document::changed, this, &CanvasView::synchronize);
    connect(document, &Document::historySelectionChanged, this, &CanvasView::synchronizeSelection);
    connect(m_scene, &QGraphicsScene::selectionChanged, this, [this] {
        if (m_synchronizing)
            return;
        for (auto it = m_items.cbegin(); it != m_items.cend(); ++it) {
            if (it.value()->isSelected()) {
                m_document->selectLayer(it.key());
                return;
            }
        }
        m_document->selectLayer({});
    });
    synchronize();
    QTimer::singleShot(0, this, &CanvasView::fitCanvas);
}

CanvasView::~CanvasView()
{
    // QWidget destroys the child scene after our members have been destroyed.
    // Clearing selected items emits selectionChanged; stop that callback before
    // it can access the already-destroyed item map during view teardown.
    disconnect(m_scene, nullptr, this, nullptr);
}

void CanvasView::synchronize()
{
    m_gradientDragging = false;
    m_distortDragging = false;
    m_synchronizing = true;
    const auto &state = m_document->state();
    m_stencilOverlay = renderStencilOverlay(state.canvasSize, state.masks);
    QSet<QUuid> retained;
    for (int index = 0; index < state.layers.size(); ++index) {
        const auto &layer = state.layers[index];
        if (layer.kind == LayerKind::Postprocess) continue;
        retained.insert(layer.id);
        auto *item = m_items.value(layer.id, nullptr);
        if (!item) {
            item = new LayerItem(m_document, layer);
            m_scene->addItem(item);
            m_items.insert(layer.id, item);
        } else {
            item->updateLayer(layer);
        }
        item->setZValue(index);
    }
    for (auto it = m_items.begin(); it != m_items.end();) {
        if (!retained.contains(it.key())) {
            delete it.value();
            it = m_items.erase(it);
        } else {
            ++it;
        }
    }
    setSceneRect(QRectF(QPointF(-160, -160), QSizeF(state.canvasSize) + QSizeF(320, 320)));
    m_synchronizing = false;
    synchronizeSelection();
    viewport()->update();
}

const Layer *CanvasView::selectedPaintLayer() const
{
    const auto *step = m_document->selectedStep();
    return step && step->hasPaint && step->paint.kind != LayerKind::Postprocess ? m_document->selectedLayer() : nullptr;
}

void CanvasView::synchronizeSelection()
{
    const auto *layer = selectedPaintLayer();
    if (m_gradientDragging && (!layer || m_gradientPreview.id != layer->id))
        cancelGradientDrag();
    if (m_distortDragging && (!distortTarget() || distortTarget()->id != m_distortPreview.id))
        cancelDistortDrag();
    m_synchronizing = true;
    for (auto it = m_items.cbegin(); it != m_items.cend(); ++it) {
        it.value()->setSelected(layer && it.key() == layer->id);
        it.value()->setCursor(m_gradientEditing && layer && layer->kind == LayerKind::Gradient && layer->gradient != GradientKind::Solid &&
                             it.key() == layer->id ? Qt::CrossCursor : Qt::OpenHandCursor);
    }
    m_synchronizing = false;
    viewport()->update();
}

void CanvasView::fitCanvas()
{
    fitInView(QRectF(QPointF(-24, -24), QSizeF(m_document->state().canvasSize) + QSizeF(48, 48)),
              Qt::KeepAspectRatio);
}

void CanvasView::drawBackground(QPainter *painter, const QRectF &rect)
{
    painter->fillRect(rect, QColor("#26292f"));
    const QRectF canvas(QPointF(0, 0), QSizeF(m_document->state().canvasSize));
    // Transparency is presented behind the scene, never baked into export.
    QPixmap tile(24, 24);
    tile.fill(QColor("#e4e4e4"));
    QPainter tilePainter(&tile);
    tilePainter.fillRect(0, 0, 12, 12, QColor("#f7f7f7"));
    tilePainter.fillRect(12, 12, 12, 12, QColor("#f7f7f7"));
    tilePainter.end();
    painter->fillRect(canvas, QBrush(tile));

    QImage composite(m_document->state().canvasSize, QImage::Format_ARGB32_Premultiplied);
    composite.fill(Qt::transparent);
    QPainter compositor(&composite);
    compositor.setRenderHint(QPainter::SmoothPixmapTransform);
    for (const auto &layer : m_document->state().layers) {
        if (layer.kind == LayerKind::Postprocess) {
            if (layer.visible && layer.opacity > 0) {
                compositor.end();
                applyPostprocessLayer(composite, layer);
                compositor.begin(&composite);
                compositor.setRenderHint(QPainter::SmoothPixmapTransform);
            }
            continue;
        }
        auto *item = m_items.value(layer.id, nullptr);
        if (!item || !layer.visible || layer.opacity <= 0)
            continue;
        compositeLayer(compositor, layer, item->image(), m_document->state().canvasSize,
                        item->sceneTransform());
    }
    compositor.end();
    painter->drawImage(QPointF(0, 0), composite);
}

void CanvasView::drawForeground(QPainter *painter, const QRectF &)
{
    if (m_showStencilOverlay && !m_stencilOverlay.isNull())
        painter->drawImage(QRectF(QPointF(0, 0), QSizeF(m_document->state().canvasSize)), m_stencilOverlay);
    const auto *stencil = m_distortDragging ? &m_distortPreview : distortTarget();
    if (m_distortEditing && stencil) {
        const auto &size = m_document->state().canvasSize;
        const auto corners = cornerPositions(stencil->pattern, size.width(), size.height());
        QPolygonF sheet;
        for (const auto &corner : corners)
            sheet << QPointF(corner.x, corner.y);
        painter->save();
        QPen pen(QColor("#65b9ff"), 2);
        pen.setCosmetic(true);
        pen.setStyle(Qt::DashLine);
        painter->setPen(pen);
        painter->setBrush(Qt::NoBrush);
        painter->drawPolygon(sheet);
        // Handles keep a constant screen size, independent of zoom.
        const QTransform sceneToScreen = painter->worldTransform();
        painter->resetTransform();
        painter->setPen(QPen(QColor("#20252b"), 2));
        for (int i = 0; i < 4; ++i) {
            painter->setBrush(m_distortDragging && i == m_distortCorner ? QColor("#65b9ff") : QColor(Qt::white));
            painter->drawRect(QRectF(sceneToScreen.map(sheet[i]) - QPointF(6, 6), QSizeF(12, 12)));
        }
        painter->restore();
    }
    const auto *layer = m_gradientDragging ? &m_gradientPreview : selectedPaintLayer();
    if (!layer || !layer->visible)
        return;
    auto *item = m_items.value(layer->id, nullptr);
    if (!item)
        return;
    painter->save();
    QPen pen(QColor("#65b9ff"));
    pen.setCosmetic(true);
    pen.setWidth(2);
    painter->setPen(pen);
    painter->setBrush(Qt::NoBrush);
    painter->drawPolygon(item->mapToScene(item->boundingRect()));
    if (m_gradientEditing && layer->kind == LayerKind::Gradient && layer->gradient != GradientKind::Solid) {
        const QPointF localStart = gradientPoint(*layer, layer->gradientStart);
        const QPointF localEnd = gradientPoint(*layer, layer->gradientEnd);
        const QPointF start = item->mapToScene(localStart);
        const QPointF end = item->mapToScene(localEnd);
        pen.setColor(Qt::white);
        pen.setStyle(Qt::DashLine);
        painter->setPen(pen);
        painter->drawLine(start, end);
        if (layer->gradient == GradientKind::Radial) {
            painter->save();
            painter->setWorldTransform(item->sceneTransform(), true);
            const qreal radius = QLineF(localStart, localEnd).length();
            painter->drawEllipse(localStart, radius, radius);
            painter->restore();
        }
        // Draw controls at a constant screen size, independent of zoom/layer scale.
        const QTransform sceneToScreen = painter->worldTransform();
        painter->resetTransform();
        QPen border(QColor("#20252b"), 2);
        painter->setPen(border);
        for (int i = 0; i < layer->colorStops.size(); ++i) {
            const auto &stop = layer->colorStops[i];
            const QPointF point = sceneToScreen.map(start + (end - start) * stop.first);
            const bool endpoint = i == 0 || i == layer->colorStops.size() - 1;
            painter->setBrush(stop.second);
            painter->drawEllipse(point, endpoint ? 8.0 : 6.0, endpoint ? 8.0 : 6.0);
        }
    }
    painter->restore();
}

void CanvasView::setGradientEditing(bool enabled)
{
    cancelGradientDrag();
    m_gradientEditing = enabled;
    updateViewportCursor();
    synchronizeSelection();
}

void CanvasView::setStencilDistortEditing(bool enabled)
{
    cancelDistortDrag();
    m_distortEditing = enabled;
    updateViewportCursor();
    viewport()->update();
}

void CanvasView::updateViewportCursor()
{
    viewport()->setCursor(m_gradientEditing || m_distortEditing ? Qt::CrossCursor : Qt::ArrowCursor);
}

const CompositionMask *CanvasView::distortTarget() const
{
    const auto *step = m_document->selectedStep();
    if (!step || step->hasPaint || step->stencils.isEmpty() ||
        (step->kind != HistoryKind::StencilPlaced && step->kind != HistoryKind::StencilEdited))
        return nullptr;
    return &step->stencils.first();
}

int CanvasView::distortHandleAt(const QPoint &position) const
{
    const auto *stencil = distortTarget();
    if (!stencil)
        return -1;
    const auto &size = m_document->state().canvasSize;
    const auto corners = cornerPositions(stencil->pattern, size.width(), size.height());
    int nearest = -1;
    qreal best = 12;
    for (int i = 0; i < 4; ++i) {
        const qreal distance = QLineF(position, mapFromScene(QPointF(corners[i].x, corners[i].y))).length();
        if (distance <= best) {
            best = distance;
            nearest = i;
        }
    }
    return nearest;
}

void CanvasView::updateDistortPreview(const QPoint &position)
{
    const auto &size = m_document->state().canvasSize;
    const QPointF scene = mapToScene(position);
    const QPointF rect[4] = {{0, 0}, {qreal(size.width()), 0},
                             {qreal(size.width()), qreal(size.height())}, {0, qreal(size.height())}};
    auto candidate = m_distortPreview;
    candidate.pattern.corners[2 * m_distortCorner] = qBound(-1000000.0, scene.x() - rect[m_distortCorner].x(), 1000000.0);
    candidate.pattern.corners[2 * m_distortCorner + 1] = qBound(-1000000.0, scene.y() - rect[m_distortCorner].y(), 1000000.0);
    // A folded sheet has no meaningful perspective: the handle stops instead.
    if (!validCornerPin(candidate.pattern, size.width(), size.height()))
        return;
    m_distortPreview = candidate;
    viewport()->update();
    // Mouse moves arrive far faster than the guide can be resampled. Moving the
    // handles is cheap; the overlay is re-rendered at most once per event-loop
    // pass, always for the latest corner positions.
    if (!m_distortOverlayPending) {
        m_distortOverlayPending = true;
        QTimer::singleShot(0, this, &CanvasView::renderDistortOverlay);
    }
}

void CanvasView::renderDistortOverlay()
{
    m_distortOverlayPending = false;
    if (!m_distortDragging)
        return;
    auto masks = m_document->state().masks;
    for (auto &mask : masks)
        if (mask.id == m_distortPreview.id)
            mask.pattern = m_distortPreview.pattern;
    // Preview at the resolution the canvas is shown at, never above canvas size.
    const qreal screenScale = std::hypot(transform().m11(), transform().m12()) * devicePixelRatioF();
    m_stencilOverlay = renderStencilOverlay(m_document->state().canvasSize, masks, qMin(1.0, screenScale));
    viewport()->update();
}

void CanvasView::cancelDistortDrag()
{
    if (!m_distortDragging)
        return;
    m_distortDragging = false;
    const auto &state = m_document->state();
    m_stencilOverlay = renderStencilOverlay(state.canvasSize, state.masks);
    viewport()->update();
}

void CanvasView::setShowStencilOverlay(bool enabled)
{
    m_showStencilOverlay = enabled;
    viewport()->update();
}

void CanvasView::cancelGradientDrag()
{
    if (!m_gradientDragging)
        return;
    const QUuid id = m_gradientPreview.id;
    m_gradientDragging = false;
    for (const auto &layer : m_document->state().layers) {
        if (layer.id == id) {
            if (auto *item = m_items.value(id, nullptr))
                item->updateLayer(layer);
            break;
        }
    }
    viewport()->update();
}

void CanvasView::mousePressEvent(QMouseEvent *event)
{
    if (m_distortEditing && event->button() == Qt::LeftButton && distortTarget()) {
        // While distorting, clicks never move or select paint layers.
        m_distortCorner = distortHandleAt(event->pos());
        if (m_distortCorner >= 0) {
            m_distortPreview = *distortTarget();
            m_distortPressPosition = event->pos();
            m_distortDragging = true;
            viewport()->update();
        }
        event->accept();
        return;
    }
    const auto *layer = selectedPaintLayer();
    if (!m_gradientEditing || event->button() != Qt::LeftButton || !layer ||
        layer->kind != LayerKind::Gradient || layer->gradient == GradientKind::Solid || !layer->visible) {
        QGraphicsView::mousePressEvent(event);
        return;
    }
    auto *item = m_items.value(layer->id, nullptr);
    if (!item)
        return;
    m_gradientPreview = *layer;
    m_gradientBefore = *layer;
    m_gradientPressPosition = event->pos();
    m_gradientStop = -1;
    const auto screenPoint = [this, item, layer](const QPointF &point) {
        return mapFromScene(item->mapToScene(gradientPoint(*layer, point)));
    };
    const QPoint start = screenPoint(layer->gradientStart);
    const QPoint end = screenPoint(layer->gradientEnd);
    if (QLineF(event->pos(), start).length() <= 11) {
        m_gradientHandle = GradientHandle::Start;
    } else if (QLineF(event->pos(), end).length() <= 11) {
        m_gradientHandle = GradientHandle::End;
    } else {
        for (int i = 1; i < layer->colorStops.size() - 1; ++i) {
            const QPointF point = QPointF(start) + QPointF(end - start) * layer->colorStops[i].first;
            if (QLineF(event->pos(), point).length() <= 9) {
                m_gradientStop = i;
                break;
            }
        }
        if (m_gradientStop >= 0) {
            m_gradientHandle = GradientHandle::ColorStop;
        } else {
            const QPointF point = item->mapFromScene(mapToScene(event->pos()));
            m_gradientPreview.gradientStart = {
                qBound(-32768.0, point.x() / layer->size.width(), 32768.0),
                qBound(-32768.0, point.y() / layer->size.height(), 32768.0)};
            m_gradientPreview.gradientEnd = m_gradientPreview.gradientStart;
            m_gradientHandle = GradientHandle::End;
        }
    }
    m_gradientDragging = true;
    viewport()->update();
    event->accept();
}

void CanvasView::updateGradientPreview(const QPoint &position)
{
    auto *item = m_items.value(m_gradientPreview.id, nullptr);
    if (!item)
        return;
    const QPointF local = item->mapFromScene(mapToScene(position));
    const QPointF normalized(qBound(-32768.0, local.x() / m_gradientPreview.size.width(), 32768.0),
                              qBound(-32768.0, local.y() / m_gradientPreview.size.height(), 32768.0));
    if (m_gradientHandle == GradientHandle::ColorStop) {
        const auto start = gradientPoint(m_gradientPreview, m_gradientPreview.gradientStart);
        const auto direction = gradientPoint(m_gradientPreview, m_gradientPreview.gradientEnd) - start;
        const qreal lengthSquared = QPointF::dotProduct(direction, direction);
        if (lengthSquared <= 0)
            return;
        auto &stops = m_gradientPreview.colorStops;
        const qreal previous = stops[m_gradientStop - 1].first;
        const qreal next = stops[m_gradientStop + 1].first;
        const qreal margin = qMin(0.0001, (next - previous) / 4.0);
        stops[m_gradientStop].first = qBound(previous + margin,
            QPointF::dotProduct(local - start, direction) / lengthSquared, next - margin);
    } else if (m_gradientHandle == GradientHandle::Start) {
        // Moving a radial center carries its radius handle along with it.
        if (m_gradientPreview.gradient == GradientKind::Radial)
            m_gradientPreview.gradientEnd += normalized - m_gradientPreview.gradientStart;
        m_gradientPreview.gradientStart = normalized;
    } else {
        m_gradientPreview.gradientEnd = normalized;
    }
    if (validGradient(m_gradientPreview))
        item->updateLayer(m_gradientPreview);
    viewport()->update();
}

void CanvasView::mouseMoveEvent(QMouseEvent *event)
{
    if (m_distortDragging) {
        updateDistortPreview(event->pos());
        event->accept();
        return;
    }
    if (!m_gradientDragging) {
        QGraphicsView::mouseMoveEvent(event);
        return;
    }
    updateGradientPreview(event->pos());
    event->accept();
}

void CanvasView::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape && m_gradientDragging) {
        cancelGradientDrag();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Escape && m_distortDragging) {
        cancelDistortDrag();
        event->accept();
        return;
    }
    QGraphicsView::keyPressEvent(event);
}

void CanvasView::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_distortDragging && event->button() == Qt::LeftButton) {
        if (event->pos() != m_distortPressPosition)
            updateDistortPreview(event->pos());
        const auto corners = m_distortPreview.pattern.corners;
        const bool changed = distortTarget() && distortTarget()->id == m_distortPreview.id &&
                             distortTarget()->pattern.corners != corners;
        cancelDistortDrag();
        if (changed)
            m_document->editMask(tr("Distort stencil"), [corners](CompositionMask &mask) { mask.pattern.corners = corners; });
        event->accept();
        return;
    }
    if (m_distortEditing && distortTarget() && event->button() == Qt::LeftButton) {
        event->accept();
        return;
    }
    if (!m_gradientDragging || event->button() != Qt::LeftButton) {
        QGraphicsView::mouseReleaseEvent(event);
        return;
    }
    if (event->pos() == m_gradientPressPosition) {
        cancelGradientDrag();
        event->accept();
        return;
    }
    updateGradientPreview(event->pos());
    const Layer preview = m_gradientPreview;
    const bool changed = preview.gradientStart != m_gradientBefore.gradientStart ||
                         preview.gradientEnd != m_gradientBefore.gradientEnd ||
                         preview.colorStops != m_gradientBefore.colorStops;
    cancelGradientDrag();
    if (changed && validGradient(preview) && preview.id == m_document->state().selectedId) {
        m_document->editSelected(tr("Position gradient"), [preview](Layer &layer) {
            layer.gradientStart = preview.gradientStart;
            layer.gradientEnd = preview.gradientEnd;
            layer.colorStops = preview.colorStops;
        });
    }
    event->accept();
}

void CanvasView::wheelEvent(QWheelEvent *event)
{
    if (!(event->modifiers() & Qt::ControlModifier)) {
        QGraphicsView::wheelEvent(event);
        return;
    }
    const qreal factor = event->angleDelta().y() > 0 ? 1.15 : 1.0 / 1.15;
    const qreal next = transform().m11() * factor;
    if (next >= 0.02 && next <= 16)
        scale(factor, factor);
    event->accept();
}

void CanvasView::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void CanvasView::dragMoveEvent(QDragMoveEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void CanvasView::dropEvent(QDropEvent *event)
{
    QStringList paths;
    for (const auto &url : event->mimeData()->urls())
        if (url.isLocalFile())
            paths.append(url.toLocalFile());
    if (!paths.isEmpty()) {
        emit imagesDropped(paths);
        event->acceptProposedAction();
    }
}

} // namespace artgui
