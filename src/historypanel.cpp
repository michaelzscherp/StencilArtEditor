#include "historypanel.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QScrollArea>
#include <QSplitter>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

namespace artgui {
namespace {
class ProcessList : public QListWidget {
public:
    using QListWidget::QListWidget;
    std::function<void(const QUuid &, int)> moveStep;
    std::function<void(const QUuid &)> deleteStep;
protected:
    bool event(QEvent *event) override
    {
        if (event->type() == QEvent::ShortcutOverride) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Delete && key->modifiers() == Qt::NoModifier) {
                event->accept();
                return true;
            }
        }
        return QListWidget::event(event);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && !itemAt(event->pos())) {
            setCurrentRow(-1);
            clearSelection();
            event->accept();
            return;
        }
        QListWidget::mousePressEvent(event);
    }

    void startDrag(Qt::DropActions) override
    {
        if (!currentItem()) return;
        auto *mime = new QMimeData;
        mime->setData("application/x-artgui-process-step", currentItem()->data(Qt::UserRole).toString().toUtf8());
        QDrag drag(this);
        drag.setMimeData(mime);
        drag.setPixmap(viewport()->grab(visualItemRect(currentItem())));
        drag.exec(Qt::MoveAction);
    }
    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (sourceRow(event->mimeData()) >= 0) event->acceptProposedAction();
        else event->ignore();
    }
    void dragMoveEvent(QDragMoveEvent *event) override
    {
        if (sourceRow(event->mimeData()) < 0) { event->ignore(); return; }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        m_dropRow = insertionRow(event->position().toPoint());
#else
        m_dropRow = insertionRow(event->pos());
#endif
        viewport()->update();
        event->acceptProposedAction();
    }
    void dragLeaveEvent(QDragLeaveEvent *event) override
    {
        m_dropRow = -1;
        viewport()->update();
        event->accept();
    }
    void dropEvent(QDropEvent *event) override
    {
        const int before = sourceRow(event->mimeData());
        if (before < 0) { event->ignore(); return; }
        const QUuid id(item(before)->data(Qt::UserRole).toString());
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const int insert = insertionRow(event->position().toPoint());
#else
        const int insert = insertionRow(event->pos());
#endif
        const int after = qBound(0, insert > before ? insert - 1 : insert, count() - 1);
        m_dropRow = -1;
        viewport()->update();
        event->setDropAction(Qt::MoveAction);
        event->accept();
        if (after != before) QTimer::singleShot(0, this, [this, id, after] { moveStep(id, after); });
    }
    void paintEvent(QPaintEvent *event) override
    {
        QListWidget::paintEvent(event);
        if (m_dropRow < 0 || count() == 0) return;
        const int y = m_dropRow >= count() ? visualItemRect(item(count() - 1)).bottom() : visualItemRect(item(m_dropRow)).top();
        QPainter painter(viewport());
        painter.setPen(QPen(palette().highlight(), 2));
        painter.drawLine(2, y, viewport()->width() - 2, y);
    }
    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Escape) {
            setCurrentRow(-1);
            clearSelection();
            event->accept();
        } else if (event->key() == Qt::Key_Delete && currentItem()) {
            deleteStep(QUuid(currentItem()->data(Qt::UserRole).toString()));
            event->accept();
        } else QListWidget::keyPressEvent(event);
    }
private:
    int sourceRow(const QMimeData *mime) const
    {
        if (!mime->hasFormat("application/x-artgui-process-step")) return -1;
        const QString id = QString::fromUtf8(mime->data("application/x-artgui-process-step"));
        for (int i = 0; i < count(); ++i)
            if (item(i)->data(Qt::UserRole).toString() == id) return i;
        return -1;
    }
    int insertionRow(const QPoint &point) const
    {
        const int row = indexAt(point).row();
        if (row < 0) return count();
        return row + (point.y() > visualItemRect(item(row)).center().y() ? 1 : 0);
    }
    int m_dropRow = -1;
};
}

HistoryPanel::HistoryPanel(Document *document, QWidget *parent)
    : QWidget(parent), m_document(document)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *splitter = new QSplitter(Qt::Vertical, this);
    splitter->setObjectName("historyEditorSplitter");
    splitter->setHandleWidth(10);
    splitter->setChildrenCollapsible(false);
    layout->addWidget(splitter);
    auto *sequence = new QGroupBox(tr("History"), splitter);
    sequence->setObjectName("historySection");
    auto *sequenceLayout = new QVBoxLayout(sequence);
    auto *intro = new QLabel(tr("Painting order · top to bottom"), sequence);
    intro->setWordWrap(true);
    intro->setToolTip(tr("Drag steps or use Earlier / Later to reorder. Later paint appears above earlier paint on the canvas."));
    sequenceLayout->addWidget(intro);
    m_nextGradient = new QLabel(this);
    m_nextGradient->setObjectName("nextGradientInfo");
    m_nextGradient->setTextFormat(Qt::PlainText);
    m_nextGradient->setWordWrap(true);
    sequenceLayout->addWidget(m_nextGradient);
    auto *list = new ProcessList(this);
    m_list = list;
    m_list->setObjectName("stencilHistoryList");
    m_list->setMinimumHeight(100);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setDragDropMode(QAbstractItemView::InternalMove);
    m_list->setDefaultDropAction(Qt::MoveAction);
    list->moveStep = [this](const QUuid &id, int row) { m_document->moveHistoryStep(id, row); refresh(); };
    list->deleteStep = [this](const QUuid &id) { m_document->removeHistoryStep(id); };
    sequenceLayout->addWidget(m_list, 1);
    splitter->addWidget(sequence);
    auto *order = new QHBoxLayout;
    m_up = new QPushButton(tr("Earlier"), this);
    m_down = new QPushButton(tr("Later"), this);
    m_duplicate = new QPushButton(tr("Duplicate"), this);
    m_duplicate->setObjectName("duplicateHistoryStep");
    m_duplicate->setToolTip(tr("Duplicate the selected paint layer, or place an independent copy of the selected stencil at the end"));
    m_delete = new QPushButton(tr("Delete"), this);
    m_up->setObjectName("historyStepEarlier");
    m_down->setObjectName("historyStepLater");
    m_delete->setObjectName("deleteHistoryStep");
    m_delete->setToolTip(tr("Deleting a stencil placement also deletes its lift. Paint passes remain and are recalculated. Undo restores the steps."));
    for (auto *button : {m_up, m_down, m_duplicate, m_delete}) order->addWidget(button);
    sequenceLayout->addLayout(order);
    const auto move = [this](int offset) {
        m_document->moveHistoryStep(m_selectedEntry, m_list->currentRow() + offset);
        refresh();
    };
    connect(m_up, &QPushButton::clicked, this, [move] { move(-1); });
    connect(m_down, &QPushButton::clicked, this, [move] { move(1); });
    connect(m_duplicate, &QPushButton::clicked, document, &Document::duplicateHistoryStep);
    connect(m_delete, &QPushButton::clicked, this, [this] { m_document->removeHistoryStep(m_selectedEntry); });
    m_notice = new QLabel(this);
    m_notice->setObjectName("processNotice");
    m_notice->setWordWrap(true);
    sequenceLayout->addWidget(m_notice);

    m_overlay = new QCheckBox(tr("Show stencil overlay"), sequence);
    m_overlay->setObjectName("showStencilOverlay");
    m_overlay->setChecked(true);
    m_overlay->setToolTip(tr("Gray areas are protected. The guide is never exported."));
    sequenceLayout->addWidget(m_overlay);
    connect(m_overlay, &QCheckBox::toggled, this, &HistoryPanel::overlayVisibilityChanged);

    auto *editorSection = new QGroupBox(tr("Editor"), splitter);
    editorSection->setObjectName("editorSection");
    editorSection->setMinimumHeight(110);
    auto *sectionLayout = new QVBoxLayout(editorSection);
    m_editorStack = new QStackedWidget(editorSection);
    sectionLayout->addWidget(m_editorStack);
    auto *empty = new QLabel(tr("Select a layer or stencil to edit."), m_editorStack);
    empty->setObjectName("emptyEditorHint");
    empty->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    empty->setWordWrap(true);
    empty->setContentsMargins(12, 24, 12, 12);
    m_editorStack->addWidget(empty);
    auto *scroll = new QScrollArea(m_editorStack);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *editor = new QWidget(scroll);
    auto *editorLayout = new QVBoxLayout(editor);
    editorLayout->setContentsMargins(0, 0, 0, 0);
    scroll->setWidget(editor);
    m_editorStack->addWidget(scroll);
    splitter->addWidget(editorSection);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 2);
    splitter->setSizes({240, 460});

    auto *nameForm = new QFormLayout;
    m_name = new QLineEdit(this);
    m_name->setObjectName("historyStepName");
    nameForm->addRow(tr("Step name"), m_name);
    editorLayout->addLayout(nameForm);
    m_editHint = new QLabel(tr("Move this lift to change which paint passes the stencil protects. Delete it to leave the stencil placed."), this);
    m_editHint->setWordWrap(true);
    editorLayout->addWidget(m_editHint);

    m_paintEditor = new QWidget(editor);
    m_paintEditor->setObjectName("historyPaintEditor");
    editorLayout->addWidget(m_paintEditor);

    m_apply = new QPushButton(tr("Apply placed stencils to this layer"), editor);
    m_apply->setObjectName("applyStencilsToLayer");
    m_apply->setToolTip(tr("Add retained clips from the currently placed stencils to this paint layer"));
    editorLayout->addWidget(m_apply);
    connect(m_apply, &QPushButton::clicked, document, &Document::applyStencilsToSelectedLayer);

    m_stencilEditor = new QGroupBox(tr("Edit stencil step"), this);
    auto *stencilForm = new QFormLayout(m_stencilEditor);
    m_pattern = new QComboBox(m_stencilEditor);
    m_pattern->setObjectName("historyStencilPattern");
    m_pattern->addItems({tr("Stripes"), tr("Rings"), tr("Waves")});
    stencilForm->addRow(tr("Pattern"), m_pattern);
    const auto spin = [this, stencilForm](const QString &label, const QString &name, double min, double max, const QString &suffix) {
        auto *field = new QDoubleSpinBox(m_stencilEditor);
        field->setObjectName(name);
        field->setRange(min, max);
        field->setDecimals(1);
        field->setKeyboardTracking(false);
        field->setSuffix(suffix);
        stencilForm->addRow(label, field);
        return field;
    };
    m_angle = spin(tr("Angle"), "historyStencilAngle", -360, 360, tr("°"));
    m_thickness = spin(tr("Thickness"), "historyStencilThickness", 0.5, 4096, tr(" px"));
    m_gap = spin(tr("Gap"), "historyStencilGap", 0, 4096, tr(" px"));
    m_offsetX = spin(tr("Offset X"), "historyStencilOffsetX", -1000000, 1000000, tr(" px"));
    m_offsetY = spin(tr("Offset Y"), "historyStencilOffsetY", -1000000, 1000000, tr(" px"));
    m_amplitude = spin(tr("Wave height"), "historyStencilAmplitude", 0, 2048, tr(" px"));
    m_wavelength = spin(tr("Wavelength"), "historyStencilWavelength", 2, 4096, tr(" px"));
    m_inverted = new QCheckBox(tr("Swap stripes and gaps"), m_stencilEditor);
    m_enabled = new QCheckBox(tr("Use this stencil"), m_stencilEditor);
    stencilForm->addRow(m_inverted);
    stencilForm->addRow(m_enabled);
    m_resetDistortion = new QPushButton(tr("Reset distortion"), m_stencilEditor);
    m_resetDistortion->setObjectName("historyStencilResetDistortion");
    m_resetDistortion->setToolTip(tr("Pin the stencil's corners back to the canvas corners. Use Distort stencil (D) to drag them."));
    stencilForm->addRow(tr("Corners"), m_resetDistortion);
    connect(m_resetDistortion, &QPushButton::clicked, this, [this] {
        m_document->editMask(tr("Reset stencil distortion"), [](CompositionMask &mask) { mask.pattern.corners = {}; });
    });
    editorLayout->addWidget(m_stencilEditor);
    m_stencilUsage = new QLabel(editor);
    m_stencilUsage->setObjectName("stencilUsageInfo");
    m_stencilUsage->setTextFormat(Qt::PlainText);
    m_stencilUsage->setWordWrap(true);
    editorLayout->addWidget(m_stencilUsage);
    const auto bind = [this](QDoubleSpinBox *field, auto setter) {
        connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this, setter](double value) {
            if (!m_refreshing) m_document->editMask(tr("Edit stencil step"), [setter, value](CompositionMask &mask) { setter(mask.pattern, value); });
        });
    };
    bind(m_angle, [](PatternSettings &p, double v) { p.angle = v; });
    bind(m_thickness, [](PatternSettings &p, double v) { const double gap = p.gap(); p.thickness = v; p.spacing = v + gap; });
    bind(m_gap, [](PatternSettings &p, double v) { p.spacing = p.thickness + v; });
    bind(m_offsetX, [](PatternSettings &p, double v) { p.offsetX = v; });
    bind(m_offsetY, [](PatternSettings &p, double v) { p.offsetY = v; });
    bind(m_amplitude, [](PatternSettings &p, double v) { p.amplitude = v; });
    bind(m_wavelength, [](PatternSettings &p, double v) { p.wavelength = v; });
    connect(m_pattern, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int value) {
        if (!m_refreshing) m_document->editMask(tr("Edit stencil pattern"), [value](CompositionMask &mask) { mask.pattern.kind = PatternKind(value + 1); });
    });
    connect(m_inverted, &QCheckBox::toggled, this, [this](bool value) {
        if (!m_refreshing) m_document->editMask(tr("Invert stencil step"), [value](CompositionMask &mask) { mask.pattern.inverted = value; });
    });
    connect(m_enabled, &QCheckBox::toggled, this, [this](bool value) {
        if (!m_refreshing) m_document->editMask(tr("Enable stencil step"), [value](CompositionMask &mask) { mask.enabled = value; });
    });
    connect(m_name, &QLineEdit::editingFinished, this, [this] {
        if (m_refreshing) return;
        const auto *step = m_document->selectedStep();
        if (!step) return;
        const QString name = m_name->text();
        if (step->hasPaint && step->paint.name != name)
            m_document->editSelected(tr("Rename paint step"), [name](Layer &layer) { layer.name = name; });
        else if (step->kind != HistoryKind::StencilLifted && !step->stencils.isEmpty() && step->stencils.first().name != name)
            m_document->editMask(tr("Rename stencil step"), [name](CompositionMask &mask) { mask.name = name; });
    });
    m_lift = new QPushButton(tr("Lift this stencil at end"), this);
    m_lift->setObjectName("historyLiftStencil");
    editorLayout->addWidget(m_lift);
    connect(m_lift, &QPushButton::clicked, document, &Document::removeMask);

    editorLayout->addStretch();
    connect(document, &Document::changed, this, [this] { m_error.clear(); refresh(); }, Qt::QueuedConnection);
    connect(document, &Document::historySelectionChanged, this, &HistoryPanel::syncSelection);
    connect(document, &Document::operationRejected, this, [this](const QString &error) {
        m_error = error;
        m_notice->setText(error);
        m_notice->show();
    });
    connect(m_list, &QListWidget::currentRowChanged, this, [this](int row) {
        if (m_refreshing) return;
        if (row >= 0 && row < m_list->count())
            m_document->selectHistoryStep(QUuid(m_list->item(row)->data(Qt::UserRole).toString()));
        else m_document->selectLayer({});
    });
    connect(m_list, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        if (m_refreshing) return;
        const QUuid id(item->data(Qt::UserRole).toString());
        const bool enabled = item->checkState() == Qt::Checked;
        m_document->selectHistoryStep(id);
        const auto *step = m_document->selectedStep();
        if (step && step->hasPaint) m_document->setLayerVisible(step->paint.id, enabled);
        else if (step && step->kind != HistoryKind::StencilLifted && !step->stencils.isEmpty())
            m_document->setMaskEnabled(step->stencils.first().id, enabled);
    });
    refresh();
}

void HistoryPanel::refresh()
{
    m_refreshing = true;
    const QSignalBlocker blocker(m_list);
    const auto &state = m_document->state();
    m_list->clear();
    for (int i = 0; i < state.history.size(); ++i) {
        const auto &step = state.history[i];
        auto *item = new QListWidgetItem(QString("%1. %2").arg(i + 1).arg(step.title), m_list);
        item->setData(Qt::UserRole, step.id.toString());
        item->setFlags(item->flags() & ~Qt::ItemIsDropEnabled);
        if (step.hasPaint || step.kind == HistoryKind::StencilPlaced || step.kind == HistoryKind::StencilEdited) {
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            item->setCheckState((step.hasPaint ? step.paint.visible : step.stencils.first().enabled) ? Qt::Checked : Qt::Unchecked);
        }
        item->setToolTip(historyEntryText(step, state.physicalWidthMm));
    }
    m_notice->setText(!m_error.isEmpty() ? m_error : state.historyRecovered ?
        tr("Earlier artwork retains its saved stencil shapes where the original sequence is unknown.") :
        QString{});
    m_notice->setVisible(!m_notice->text().isEmpty());
    m_refreshing = false;
    syncSelection();
}

void HistoryPanel::syncSelection()
{
    const QSignalBlocker blocker(m_list);
    m_selectedEntry = m_document->state().selectedStepId;
    m_list->setCurrentRow(-1);
    for (int i = 0; i < m_list->count(); ++i) {
        if (QUuid(m_list->item(i)->data(Qt::UserRole).toString()) == m_selectedEntry) {
            m_list->setCurrentRow(i);
            m_list->scrollToItem(m_list->item(i));
            break;
        }
    }
    refreshDetails();
}

void HistoryPanel::refreshDetails()
{
    m_refreshing = true;
    const auto *entry = m_document->selectedStep();
    m_editorStack->setCurrentIndex(entry ? 1 : 0);
    const bool stencil = entry && (entry->kind == HistoryKind::StencilPlaced || entry->kind == HistoryKind::StencilEdited);
    const bool paint = entry && entry->hasPaint;
    m_name->setEnabled(entry && entry->kind != HistoryKind::StencilLifted);
    m_name->setText(!entry ? QString{} : entry->hasPaint ? entry->paint.name : entry->stencils.first().name);
    m_stencilEditor->setVisible(stencil);
    m_paintEditor->setVisible(paint);
    const auto &state = m_document->state();
    m_nextGradient->setText(nextGradientSummary(state));
    m_nextGradient->setVisible(!state.masks.isEmpty());
    m_overlay->setVisible(!state.masks.isEmpty());
    const auto enabledStencils = std::count_if(state.masks.cbegin(), state.masks.cend(),
        [](const CompositionMask &mask) { return mask.enabled; });
    m_apply->setEnabled(paint && entry->paint.kind != LayerKind::Postprocess && enabledStencils > 0 && entry->paint.paintedStencils.size() + enabledStencils <= 128);
    m_apply->setVisible(paint && entry->paint.kind != LayerKind::Postprocess && enabledStencils > 0);
    m_stencilUsage->setVisible(stencil);
    m_stencilUsage->setText(stencil ? stencilUseSummary(state, entry->stencils.first()) : QString{});
    const bool active = stencil && std::any_of(state.masks.cbegin(), state.masks.cend(),
        [entry](const CompositionMask &mask) { return mask.id == entry->stencils.first().id; });
    m_lift->setVisible(stencil);
    m_lift->setEnabled(active);
    m_lift->setText(active ? tr("Lift this stencil at end") : tr("Stencil already lifted"));
    if (stencil) {
        const auto &mask = entry->stencils.first();
        const auto &p = mask.pattern;
        m_pattern->setCurrentIndex(int(p.kind) - 1);
        m_angle->setValue(p.angle);
        m_angle->setEnabled(p.kind != PatternKind::Rings);
        m_thickness->setValue(p.thickness);
        m_gap->setValue(p.gap());
        m_offsetX->setValue(p.offsetX);
        m_offsetY->setValue(p.offsetY);
        m_amplitude->setValue(p.amplitude);
        m_wavelength->setValue(p.wavelength);
        m_amplitude->setEnabled(p.kind == PatternKind::Waves);
        m_wavelength->setEnabled(p.kind == PatternKind::Waves);
        m_inverted->setChecked(p.inverted);
        m_resetDistortion->setEnabled(p.distorted());
        m_enabled->setChecked(mask.enabled);
    }
    m_editHint->setVisible(entry && entry->kind == HistoryKind::StencilLifted);
    const int row = m_list->currentRow();
    m_up->setEnabled(entry && row > 0);
    m_down->setEnabled(entry && row >= 0 && row + 1 < state.history.size());
    m_delete->setEnabled(entry);
    m_duplicate->setEnabled((paint && state.layers.size() < 256) || (stencil && state.masks.size() < 64));
    m_refreshing = false;
}

} // namespace artgui
