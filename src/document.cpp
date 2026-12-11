#include "document.h"
#include "gradientutils.h"
#include "renderer.h"
#include "projectio.h"

#include <QUndoCommand>
#include <algorithm>
#include <cmath>
#include <utility>

namespace artgui {

// State snapshots and step paint sources share QImage pixel storage.
class StateCommand : public QUndoCommand {
public:
    StateCommand(Document *document, DocumentState before, DocumentState after, const QString &description)
        : QUndoCommand(description), m_document(document),
          m_before(std::move(before)), m_after(std::move(after)) {}
    void undo() override { m_document->apply(m_before); }
    void redo() override { m_document->apply(m_after); }
private:
    Document *m_document;
    DocumentState m_before, m_after;
};

Document::Document(QObject *parent) : QObject(parent), m_undo(this) {}

int Document::selectedIndex() const
{
    for (int i = 0; i < m_state.layers.size(); ++i)
        if (m_state.layers[i].id == m_state.selectedId) return i;
    return -1;
}

int Document::paintStepIndex(const QUuid &id) const
{
    for (int i = 0; i < m_state.history.size(); ++i)
        if (m_state.history[i].hasPaint && m_state.history[i].paint.id == id) return i;
    return -1;
}

int Document::maskStepIndex(const QUuid &id) const
{
    for (int i = int(m_state.history.size()) - 1; i >= 0; --i) {
        const auto &step = m_state.history[i];
        if ((step.kind == HistoryKind::StencilPlaced || step.kind == HistoryKind::StencilEdited) &&
            !step.stencils.isEmpty() && step.stencils.first().id == id) {
            if (const auto *selected = selectedStep(); selected && selected->id == step.id) return i;
        }
    }
    for (int i = int(m_state.history.size()) - 1; i >= 0; --i) {
        const auto &step = m_state.history[i];
        if ((step.kind == HistoryKind::StencilPlaced || step.kind == HistoryKind::StencilEdited) &&
            !step.stencils.isEmpty() && step.stencils.first().id == id) return i;
    }
    return -1;
}

const Layer *Document::selectedLayer() const
{
    const int index = selectedIndex();
    return index < 0 ? nullptr : &m_state.layers[index];
}

const HistoryEntry *Document::selectedStep() const
{
    for (const auto &step : m_state.history)
        if (step.id == m_state.selectedStepId) return &step;
    return nullptr;
}

void Document::selectHistoryStep(const QUuid &id)
{
    for (const auto &step : m_state.history) {
        if (step.id != id) continue;
        m_state.selectedStepId = id;
        if (step.hasPaint) m_state.selectedId = step.paint.id;
        else if (!step.stencils.isEmpty()) m_state.selectedMaskId = step.stencils.first().id;
        emit selectionChanged();
        emit maskSelectionChanged();
        emit historySelectionChanged();
        return;
    }
}

void Document::selectLayer(const QUuid &id)
{
    const int index = paintStepIndex(id);
    if (!id.isNull() && index < 0) return;
    m_state.selectedId = id;
    m_state.selectedStepId = index >= 0 ? m_state.history[index].id : QUuid{};
    emit selectionChanged();
    emit maskSelectionChanged();
    emit historySelectionChanged();
}

void Document::apply(const DocumentState &state)
{
    m_state = state;
    emit changed();
    emit selectionChanged();
    emit maskSelectionChanged();
    emit historySelectionChanged();
}

void Document::reset(const DocumentState &state)
{
    auto next = state;
    prepareEditableHistory(next);
    QString error;
    if (!replayHistory(next, &error)) {
        emit operationRejected(error);
        return;
    }
    m_undo.clear();
    apply(next);
    m_undo.setClean();
}

bool Document::commit(const QString &description, DocumentState next)
{
    QString error;
    if (!replayHistory(next, &error)) {
        emit operationRejected(error);
        return false;
    }
    m_undo.push(new StateCommand(this, m_state, std::move(next), description));
    return true;
}

void Document::addImage(const QImage &image, const QString &name)
{
    if (image.isNull() || m_state.layers.size() >= 256) return;
    Layer layer;
    layer.name = name;
    layer.kind = LayerKind::Image;
    layer.image = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
    layer.size = image.size();
    layer.scale = std::min({1.0, qreal(m_state.canvasSize.width()) / image.width(),
                           qreal(m_state.canvasSize.height()) / image.height()});
    layer.position = QPointF((m_state.canvasSize.width() - image.width()) / 2.0,
                             (m_state.canvasSize.height() - image.height()) / 2.0);
    HistoryEntry step;
    step.kind = HistoryKind::LayerAdded;
    step.hasPaint = true;
    step.paint = layer;
    step.canvasSize = m_state.canvasSize;
    step.captureTransform = layerTransform(layer);
    auto next = m_state;
    next.history.append(step);
    next.selectedId = layer.id;
    next.selectedStepId = step.id;
    commit(tr("Import image"), std::move(next));
}

void Document::addGradient(GradientKind kind) { addPaint(kind, Qt::white); }
void Document::addColorFill(const QColor &color)
{
    if (color.isValid()) addPaint(GradientKind::Solid, color);
}

void Document::addPassepartout()
{
    if (m_state.layers.size() >= 256) return;
    Layer layer;
    layer.kind = LayerKind::Passepartout;
    layer.name = tr("Passepartout %1").arg(m_state.layers.size() + 1);
    layer.size = m_state.canvasSize;
    const qreal shortSide = qMin(layer.size.width(), layer.size.height());
    const qreal margin = qMin(shortSide / 10.0, (shortSide - 1.0) / 2.0);
    layer.passepartoutMargins = {margin, margin, margin, margin};
    HistoryEntry step;
    step.kind = HistoryKind::LayerAdded;
    step.hasPaint = true;
    step.canvasSize = m_state.canvasSize;
    step.paint = layer;
    step.useActiveStencils = false;
    auto next = m_state;
    next.history.append(step);
    next.selectedId = layer.id;
    next.selectedStepId = step.id;
    commit(tr("Add passepartout"), std::move(next));
}

void Document::addPostprocess(PostprocessKind kind)
{
    if (m_state.layers.size() >= 256) return;
    Layer layer;
    layer.kind = LayerKind::Postprocess;
    layer.size = m_state.canvasSize;
    layer.postprocess.kind = kind;
    if (kind == PostprocessKind::ColorDots) layer.postprocess.cellSize = 6;
    layer.name = kind == PostprocessKind::Dither ? tr("Dithering %1").arg(m_state.layers.size() + 1) :
                                                 tr("Color dots %1").arg(m_state.layers.size() + 1);
    HistoryEntry step;
    step.kind = HistoryKind::LayerAdded;
    step.hasPaint = true;
    step.canvasSize = m_state.canvasSize;
    step.paint = layer;
    step.useActiveStencils = false;
    auto next = m_state;
    next.history.append(step);
    next.selectedId = layer.id;
    next.selectedStepId = step.id;
    commit(tr("Add postprocess"), std::move(next));
}

bool Document::resizeCanvas(const QSize &size, bool scaleArtwork)
{
    if (!validImageSize(size)) {
        emit operationRejected(tr("Use positive canvas dimensions up to 16,384 pixels per side and 64 megapixels."));
        return false;
    }
    if (size == m_state.canvasSize) return true;
    const auto oldSize = m_state.canvasSize;
    const qreal factor = scaleArtwork ? qMin(qreal(size.width()) / oldSize.width(),
                                            qreal(size.height()) / oldSize.height()) : 1.0;
    const QPointF offset((size.width() - oldSize.width() * factor) / 2.0,
                         (size.height() - oldSize.height() * factor) / 2.0);
    auto next = m_state;
    next.canvasSize = size;
    for (auto &step : next.history) {
        // Capture coordinates are independent of the layer's current transform.
        const QTransform captureResize(factor, 0, 0, factor,
            (size.width() - step.canvasSize.width() * factor) / 2.0,
            (size.height() - step.canvasSize.height() * factor) / 2.0);
        step.captureTransform *= captureResize;
        const auto &transform = step.captureTransform;
        for (qreal value : {transform.m11(), transform.m12(), transform.m21(), transform.m22(), transform.dx(), transform.dy()}) {
            if (!std::isfinite(value) || qAbs(value) > 1e9) {
                emit operationRejected(tr("The resized stencil placement exceeds the supported coordinate range."));
                return false;
            }
        }
        const QSizeF stepSize(step.canvasSize);
        step.canvasSize = size;
        for (auto &mask : step.stencils) {
            auto &p = mask.pattern;
            if (p.distorted()) {
                // Re-pin the new canvas corners to where the old pin places
                // them, so the perspective is kept exactly, also for a new
                // aspect ratio. Resizing maps old o to (o - oldCenter) * factor + newCenter.
                const auto pin = cornerPinTransform(p, stepSize.width(), stepSize.height());
                const QPointF oldCenter(stepSize.width() / 2.0, stepSize.height() / 2.0);
                const QPointF newCenter(size.width() / 2.0, size.height() / 2.0);
                const QPointF rect[4] = {{0, 0}, {qreal(size.width()), 0},
                                         {qreal(size.width()), qreal(size.height())}, {0, qreal(size.height())}};
                for (int i = 0; i < 4; ++i) {
                    const QPointF source = (rect[i] - newCenter) / factor + oldCenter;
                    const auto pinned = mapPoint(pin, source.x(), source.y());
                    const QPointF target = (QPointF(pinned.x, pinned.y) - oldCenter) * factor + newCenter;
                    p.corners[2 * i] = target.x() - rect[i].x();
                    p.corners[2 * i + 1] = target.y() - rect[i].y();
                }
            }
            p.spacing *= factor;
            p.thickness *= factor;
            p.offsetX *= factor;
            p.offsetY *= factor;
            if (p.kind == PatternKind::Waves) {
                p.amplitude *= factor;
                p.wavelength *= factor;
            }
            if (!validPattern(p) || !validCornerPin(p, size.width(), size.height())) {
                emit operationRejected(tr("The resized stencil exceeds its supported size range. Use a less extreme size or keep the artwork size."));
                return false;
            }
        }
        if (!step.hasPaint) continue;
        auto &layer = step.paint;
        if (layer.kind == LayerKind::Postprocess) {
            layer.size = size;
            layer.postprocess.cellSize = qMax(1, qRound(layer.postprocess.cellSize * factor));
            for (auto &point : layer.postprocess.offsets) point *= factor;
            if (!validPostprocess(layer.postprocess)) {
                emit operationRejected(tr("The resized postprocess exceeds its supported cell size or offsets. Reduce these settings or keep the artwork size."));
                return false;
            }
        } else if (layer.kind == LayerKind::Passepartout && layer.size == oldSize &&
            layer.position.isNull() && layer.scale == 1.0 && layer.rotation == 0.0) {
            layer.size = size;
            layer.passepartoutMargins *= factor;
        } else {
            const QPointF center(layer.size.width() / 2.0, layer.size.height() / 2.0);
            layer.position = (layer.position + center) * factor + offset - center;
            layer.scale *= factor;
        }
        if (!validPassepartout(layer) || layer.scale < 0.001 || layer.scale > 100 ||
            qAbs(layer.position.x()) > 1000000 || qAbs(layer.position.y()) > 1000000) {
            emit operationRejected(tr("The resized layer or passepartout exceeds its supported dimensions. Scale the artwork or reduce the margins first."));
            return false;
        }
    }
    return commit(tr("Resize canvas"), std::move(next));
}

void Document::addPaint(GradientKind kind, const QColor &color)
{
    if (m_state.layers.size() >= 256) return;
    Layer layer;
    layer.name = kind == GradientKind::Solid ? tr("Fill %1").arg(m_state.layers.size() + 1) :
                                             tr("Gradient %1").arg(m_state.layers.size() + 1);
    layer.size = m_state.canvasSize;
    layer.gradient = kind;
    resetGradientPlacement(layer);
    if (const auto *source = selectedLayer(); source && source->kind == LayerKind::Image) {
        layer.size = source->size;
        layer.position = source->position;
        layer.scale = source->scale;
        layer.rotation = source->rotation;
        layer.mask = source->image;
        if (!source->mask.isNull()) {
            QPainter painter(&layer.mask);
            painter.setCompositionMode(QPainter::CompositionMode_DestinationIn);
            painter.drawImage(QRectF(QPointF(0, 0), QSizeF(layer.size)), source->mask);
        }
        layer.pattern = source->pattern;
        layer.paintedStencils = source->paintedStencils;
        layer.blend = BlendMode::Overlay;
        layer.opacity = 0.65;
        resetGradientPlacement(layer);
    }
    if (kind == GradientKind::Solid) layer.colorStops = {{0.0, color}, {1.0, color}};
    HistoryEntry step;
    step.kind = HistoryKind::LayerAdded;
    step.hasPaint = true;
    step.canvasSize = m_state.canvasSize;
    step.paint = layer;
    step.fixedStencils = layer.paintedStencils;
    step.captureTransform = layerTransform(layer);
    auto next = m_state;
    next.history.append(step);
    next.selectedId = layer.id;
    next.selectedStepId = step.id;
    commit(kind == GradientKind::Solid ? tr("Paint color fill") :
           kind == GradientKind::Linear ? tr("Paint linear gradient") : tr("Paint radial gradient"), std::move(next));
}

void Document::duplicateSelected()
{
    const int index = paintStepIndex(m_state.selectedId);
    if (index < 0 || m_state.layers.size() >= 256) return;
    auto next = m_state;
    auto copy = next.history[index];
    copy.id = QUuid::createUuid();
    copy.paint.id = QUuid::createUuid();
    copy.paint.name += tr(" copy");
    if (copy.paint.kind != LayerKind::Passepartout && copy.paint.kind != LayerKind::Postprocess)
        copy.paint.position += QPointF(24, 24);
    next.history.insert(index + 1, copy);
    next.selectedId = copy.paint.id;
    next.selectedStepId = copy.id;
    commit(tr("Duplicate paint step"), std::move(next));
}

void Document::removeSelected()
{
    const int index = paintStepIndex(m_state.selectedId);
    if (index >= 0) removeHistoryStep(m_state.history[index].id);
}

void Document::moveSelected(int direction)
{
    const int layerIndex = selectedIndex();
    const int other = layerIndex + direction;
    if (layerIndex < 0 || other < 0 || other >= m_state.layers.size()) return;
    const int index = paintStepIndex(m_state.selectedId);
    moveHistoryStep(m_state.history[index].id, paintStepIndex(m_state.layers[other].id));
}

void Document::editSelected(const QString &description, const std::function<void(Layer &)> &edit)
{
    const int index = paintStepIndex(m_state.selectedId);
    const auto *current = selectedLayer();
    if (index < 0 || !current) return;
    Layer paint = *current;
    edit(paint);
    auto next = m_state;
    auto &step = next.history[index];
    if (!sameCapturedStencils(current->paintedStencils, paint.paintedStencils)) {
        step.fixedStencils = paint.paintedStencils;
        step.useActiveStencils = false;
    }
    step.paint = paint;
    next.selectedStepId = step.id;
    commit(description, std::move(next));
}

void Document::setLayerVisible(const QUuid &id, bool visible)
{
    const int index = paintStepIndex(id);
    if (index < 0 || m_state.history[index].paint.visible == visible) return;
    auto next = m_state;
    next.history[index].paint.visible = visible;
    commit(tr("Change paint visibility"), std::move(next));
}

int Document::selectedMaskIndex() const
{
    for (int i = 0; i < m_state.masks.size(); ++i)
        if (m_state.masks[i].id == m_state.selectedMaskId) return i;
    return -1;
}

const CompositionMask *Document::selectedMask() const
{
    const auto *step = selectedStep();
    if (step && (step->kind == HistoryKind::StencilPlaced || step->kind == HistoryKind::StencilEdited) &&
        !step->stencils.isEmpty() && step->stencils.first().id == m_state.selectedMaskId)
        return &step->stencils.first();
    const int index = selectedMaskIndex();
    return index < 0 ? nullptr : &m_state.masks[index];
}

void Document::selectMask(const QUuid &id)
{
    const int index = maskStepIndex(id);
    if (!id.isNull() && index < 0) return;
    m_state.selectedMaskId = id;
    if (index >= 0) m_state.selectedStepId = m_state.history[index].id;
    emit maskSelectionChanged();
    emit historySelectionChanged();
}

void Document::addMask(PatternKind kind)
{
    if (m_state.masks.size() >= 64 || kind == PatternKind::None) return;
    CompositionMask mask;
    mask.name = tr("Stencil %1").arg(1 + std::count_if(m_state.history.cbegin(), m_state.history.cend(),
        [](const HistoryEntry &step) { return step.kind == HistoryKind::StencilPlaced; }));
    mask.pattern.kind = kind;
    HistoryEntry step;
    step.kind = HistoryKind::StencilPlaced;
    step.canvasSize = m_state.canvasSize;
    step.stencils = {mask};
    auto next = m_state;
    next.history.append(step);
    next.selectedMaskId = mask.id;
    next.selectedStepId = step.id;
    commit(tr("Place stencil"), std::move(next));
}

void Document::duplicateMask()
{
    const auto *selected = selectedMask();
    if (!selected || m_state.masks.size() >= 64) return;
    CompositionMask mask = *selected;
    mask.id = QUuid::createUuid();
    mask.name += tr(" copy");
    HistoryEntry step;
    step.kind = HistoryKind::StencilPlaced;
    step.canvasSize = m_state.canvasSize;
    step.stencils = {mask};
    auto next = m_state;
    next.history.append(step);
    next.selectedMaskId = mask.id;
    next.selectedStepId = step.id;
    commit(tr("Duplicate stencil"), std::move(next));
}

void Document::removeMask()
{
    const int index = selectedMaskIndex();
    if (index < 0) return;
    HistoryEntry step;
    step.kind = HistoryKind::StencilLifted;
    step.canvasSize = m_state.canvasSize;
    step.stencils = {m_state.masks[index]};
    auto next = m_state;
    next.history.append(step);
    next.selectedMaskId = {};
    next.selectedStepId = step.id;
    commit(tr("Lift stencil"), std::move(next));
}

void Document::editMask(const QString &description, const std::function<void(CompositionMask &)> &edit)
{
    const int index = maskStepIndex(m_state.selectedMaskId);
    if (index < 0) return;
    auto next = m_state;
    edit(next.history[index].stencils.first());
    next.selectedStepId = next.history[index].id;
    commit(description, std::move(next));
}

void Document::setMaskEnabled(const QUuid &id, bool enabled)
{
    const int index = maskStepIndex(id);
    if (index < 0 || m_state.history[index].stencils.first().enabled == enabled) return;
    auto next = m_state;
    next.history[index].stencils.first().enabled = enabled;
    commit(tr("Toggle stencil step"), std::move(next));
}

void Document::applyStencilsToSelectedLayer()
{
    const int index = paintStepIndex(m_state.selectedId);
    const auto *layer = selectedLayer();
    if (index < 0 || !layer || layer->kind == LayerKind::Postprocess || m_state.masks.isEmpty()) return;
    auto next = m_state;
    auto &step = next.history[index];
    step.fixedStencils = layer->paintedStencils;
    step.useActiveStencils = false;
    for (const auto &mask : m_state.masks)
        if (mask.enabled)
            step.fixedStencils.append({mask.pattern, m_state.canvasSize, layerTransform(*layer), mask.id, mask.name});
    commit(tr("Apply stencils to paint step"), std::move(next));
}

bool Document::moveHistoryStep(const QUuid &id, int destination)
{
    int index = -1;
    for (int i = 0; i < m_state.history.size(); ++i)
        if (m_state.history[i].id == id) index = i;
    if (index < 0 || destination < 0 || destination >= m_state.history.size() || index == destination) return false;
    auto next = m_state;
    next.history.move(index, destination);
    next.selectedStepId = id;
    return commit(tr("Reorder process step"), std::move(next));
}

bool Document::removeHistoryStep(const QUuid &id)
{
    int index = -1;
    for (int i = 0; i < m_state.history.size(); ++i)
        if (m_state.history[i].id == id) index = i;
    if (index < 0) return false;
    auto next = m_state;
    const auto removed = next.history[index];
    next.history.removeAt(index);
    if (removed.kind == HistoryKind::StencilPlaced) {
        const auto stencilId = removed.stencils.first().id;
        next.history.erase(std::remove_if(next.history.begin(), next.history.end(), [&stencilId](const HistoryEntry &step) {
            return !step.hasPaint && !step.stencils.isEmpty() && step.stencils.first().id == stencilId;
        }), next.history.end());
    }
    next.selectedStepId = next.history.isEmpty() ? QUuid{} : next.history[qMin(index, int(next.history.size()) - 1)].id;
    return commit(tr("Delete process step"), std::move(next));
}

void Document::duplicateHistoryStep()
{
    const auto *step = selectedStep();
    if (!step) return;
    if (step->hasPaint) duplicateSelected();
    else if (step->kind == HistoryKind::StencilPlaced || step->kind == HistoryKind::StencilEdited)
        duplicateMask();
}

void Document::setPhysicalWidthMm(double width)
{
    if (!std::isfinite(width) || width < 0 || width > 1000000 || width == m_state.physicalWidthMm) return;
    auto next = m_state;
    next.physicalWidthMm = width;
    commit(tr("Set physical canvas width"), std::move(next));
}

} // namespace artgui
