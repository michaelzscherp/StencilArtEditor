#include "gradienteditor.h"
#include "gradientutils.h"

#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPixmap>
#include <QIcon>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>

namespace artgui {

class GradientRamp : public QWidget {
public:
    explicit GradientRamp(QWidget *parent) : QWidget(parent) { setMinimumHeight(30); }
    void setStops(const QGradientStops &stops) { m_stops = stops; update(); }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        for (int y = 0; y < height(); y += 8)
            for (int x = 0; x < width(); x += 8)
                painter.fillRect(x, y, 8, 8, ((x / 8 + y / 8) % 2) ? QColor("#dddddd") : QColor("#ffffff"));
        QLinearGradient gradient(0, 0, width(), 0);
        gradient.setStops(m_stops);
        painter.fillRect(rect(), gradient);
        painter.setPen(QColor("#777777"));
        painter.drawRect(rect().adjusted(0, 0, -1, -1));
    }
private:
    QGradientStops m_stops;
};

GradientEditor::GradientEditor(Document *document, QWidget *parent)
    : QWidget(parent), m_document(document)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *form = new QFormLayout;
    m_typeForm = form;
    m_kind = new QComboBox(this);
    m_kind->setObjectName("gradientKind");
    m_kind->addItems({tr("Linear"), tr("Radial"), tr("Solid color fill")});
    form->addRow(tr("Type"), m_kind);
    m_count = new QSpinBox(this);
    m_count->setObjectName("gradientColorCount");
    m_count->setRange(2, 32);
    m_count->setKeyboardTracking(false);
    m_count->setToolTip(tr("Changing the count samples the current gradient at evenly spaced positions"));
    form->addRow(tr("Colors"), m_count);
    layout->addLayout(form);
    m_ramp = new GradientRamp(this);
    layout->addWidget(m_ramp);
    auto *colorsHint = new QLabel(tr("Blend from Color 1 to Color 2 to Color 3, and so on. Add a color or double-click a color below to change it."), this);
    m_colorsHint = colorsHint;
    colorsHint->setWordWrap(true);
    colorsHint->setObjectName("gradientColorsHint");
    layout->addWidget(colorsHint);
    m_stops = new QListWidget(this);
    m_stops->setObjectName("gradientStopList");
    m_stops->setToolTip(tr("Colors blend in this order. Double-click a color to edit it."));
    m_stops->setMaximumHeight(135);
    m_stops->setMinimumHeight(75);
    layout->addWidget(m_stops);
    auto *buttons = new QHBoxLayout;
    m_add = new QPushButton(tr("Add color…"), this);
    m_add->setObjectName("addGradientColor");
    m_add->setToolTip(tr("Choose a new color to blend between existing colors"));
    m_remove = new QPushButton(tr("Remove color"), this);
    m_remove->setObjectName("removeGradientColor");
    buttons->addWidget(m_add);
    buttons->addWidget(m_remove);
    layout->addLayout(buttons);
    auto *stopForm = new QFormLayout;
    m_stopForm = stopForm;
    m_color = new QPushButton(this);
    m_color->setObjectName("gradientStopColor");
    stopForm->addRow(tr("Selected color"), m_color);
    m_position = new QDoubleSpinBox(this);
    m_position->setObjectName("gradientStopPosition");
    m_position->setRange(0, 100);
    m_position->setDecimals(2);
    m_position->setSuffix(tr(" %"));
    m_position->setKeyboardTracking(false);
    stopForm->addRow(tr("Blend position"), m_position);
    layout->addLayout(stopForm);
    auto *place = new QPushButton(tr("Position existing gradient (G)"), this);
    m_place = place;
    place->setObjectName("placeGradientButton");
    auto *reset = new QPushButton(tr("Reset placement"), this);
    m_reset = reset;
    reset->setObjectName("resetGradientPlacement");
    layout->addWidget(place);
    layout->addWidget(reset);
    auto *hint = new QLabel(tr("Edit this gradient directly on the canvas. Changes update its existing paint step. Toggle Position gradient off to move the whole layer."), this);
    m_hint = hint;
    hint->setWordWrap(true);
    layout->addWidget(hint);

    connect(document, &Document::changed, this, &GradientEditor::refresh);
    connect(document, &Document::selectionChanged, this, &GradientEditor::refresh);
    connect(m_stops, &QListWidget::currentRowChanged, this, [this](int row) {
        if (!m_refreshing && row >= 0) {
            m_stopIndex = row;
            refreshStop();
        }
    });
    connect(m_stops, &QListWidget::itemDoubleClicked, this, &GradientEditor::chooseColor);
    connect(m_kind, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int kind) {
        if (!m_refreshing)
            m_document->editSelected(tr("Change paint type"), [kind](Layer &layer) {
                layer.gradient = GradientKind(kind);
                if (layer.gradient == GradientKind::Solid) {
                    const QColor color = layer.colorStops.first().second;
                    layer.colorStops = {{0.0, color}, {1.0, color}};
                }
            });
    });
    connect(m_count, qOverload<int>(&QSpinBox::valueChanged), this, [this](int count) {
        if (!m_refreshing) {
            m_document->editSelected(tr("Change gradient color count"), [count](Layer &layer) {
                layer.colorStops = resampleGradient(layer.colorStops, count);
            });
        }
    });
    connect(m_position, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double value) {
        const auto *layer = m_document->selectedLayer();
        if (m_refreshing || !layer || m_stopIndex <= 0 || m_stopIndex >= layer->colorStops.size() - 1)
            return;
        const int index = m_stopIndex;
        const qreal previous = layer->colorStops[index - 1].first;
        const qreal next = layer->colorStops[index + 1].first;
        const qreal margin = qMin(0.0001, (next - previous) / 4.0);
        const qreal position = qBound(previous + margin, value / 100.0, next - margin);
        m_document->editSelected(tr("Move gradient color"), [index, position](Layer &l) { l.colorStops[index].first = position; });
    });
    connect(m_add, &QPushButton::clicked, this, &GradientEditor::addColor);
    connect(m_remove, &QPushButton::clicked, this, &GradientEditor::removeColor);
    connect(m_color, &QPushButton::clicked, this, &GradientEditor::chooseColor);
    connect(place, &QPushButton::clicked, this, &GradientEditor::placementRequested);
    connect(reset, &QPushButton::clicked, this, [this] {
        m_document->editSelected(tr("Reset gradient placement"), [](Layer &layer) { resetGradientPlacement(layer); });
    });
    refresh();
}

void GradientEditor::refresh()
{
    const auto *layer = m_document->selectedLayer();
    setEnabled(layer && layer->kind == LayerKind::Gradient);
    if (!layer || layer->kind != LayerKind::Gradient)
        return;
    m_refreshing = true;
    const QSignalBlocker blocker(m_stops);
    if (m_layerId != layer->id) {
        m_layerId = layer->id;
        m_stopIndex = 0;
    }
    m_stopIndex = std::clamp(m_stopIndex, 0, int(layer->colorStops.size()) - 1);
    m_kind->setCurrentIndex(int(layer->gradient));
    const bool solid = layer->gradient == GradientKind::Solid;
    m_count->setVisible(!solid);
    m_typeForm->labelForField(m_count)->setVisible(!solid);
    m_colorsHint->setVisible(!solid);
    m_stops->setVisible(!solid);
    m_add->setVisible(!solid);
    m_remove->setVisible(!solid);
    m_position->setVisible(!solid);
    m_stopForm->labelForField(m_position)->setVisible(!solid);
    m_place->setVisible(!solid);
    m_reset->setVisible(!solid);
    m_hint->setVisible(!solid);
    m_count->setValue(int(layer->colorStops.size()));
    m_ramp->setStops(layer->colorStops);
    m_stops->clear();
    for (int i = 0; i < layer->colorStops.size(); ++i) {
        const auto &stop = layer->colorStops[i];
        auto *item = new QListWidgetItem(tr("Color %1   %2%   %3").arg(i + 1).arg(stop.first * 100.0, 0, 'f', 2)
                                         .arg(stop.second.name(QColor::HexArgb)), m_stops);
        QPixmap swatch(18, 18);
        swatch.fill(stop.second);
        item->setIcon(QIcon(swatch));
    }
    m_stops->setCurrentRow(m_stopIndex);
    m_add->setEnabled(layer->colorStops.size() < 32);
    m_refreshing = false;
    refreshStop();
}

void GradientEditor::refreshStop()
{
    const auto *layer = m_document->selectedLayer();
    if (!layer || m_stopIndex < 0 || m_stopIndex >= layer->colorStops.size())
        return;
    const QSignalBlocker blocker(m_position);
    const auto &stop = layer->colorStops[m_stopIndex];
    m_color->setText(layer->gradient == GradientKind::Solid ? tr("Change fill color…") :
                                                          tr("Change Color %1…").arg(m_stopIndex + 1));
    m_color->setToolTip(stop.second.name(QColor::HexArgb));
    m_color->setStyleSheet(QString("background-color: %1; color: %2;")
        .arg(stop.second.name(), stop.second.lightness() > 140 ? "#111111" : "#ffffff"));
    m_position->setValue(stop.first * 100.0);
    const bool interior = m_stopIndex > 0 && m_stopIndex < layer->colorStops.size() - 1;
    m_position->setEnabled(interior);
    m_remove->setEnabled(interior);
}

void GradientEditor::addColor()
{
    const auto *layer = m_document->selectedLayer();
    if (!layer || layer->kind != LayerKind::Gradient || layer->gradient == GradientKind::Solid ||
        layer->colorStops.size() >= 32)
        return;
    int index = 1;
    for (int i = 2; i < layer->colorStops.size(); ++i)
        if (layer->colorStops[i].first - layer->colorStops[i - 1].first >
            layer->colorStops[index].first - layer->colorStops[index - 1].first)
            index = i;
    const qreal position = (layer->colorStops[index - 1].first + layer->colorStops[index].first) / 2.0;
    const auto layerId = layer->id;
    const auto stops = layer->colorStops;
    const QColor color = QColorDialog::getColor(gradientColorAt(stops, position),
        this, tr("Add gradient color"), QColorDialog::ShowAlphaChannel);
    layer = m_document->selectedLayer();
    if (!color.isValid() || !layer || layer->id != layerId || layer->colorStops != stops)
        return;
    m_stopIndex = index;
    m_document->editSelected(tr("Add gradient color"), [index, position, color](Layer &l) {
        l.colorStops.insert(index, {position, color});
    });
}

void GradientEditor::removeColor()
{
    const auto *layer = m_document->selectedLayer();
    if (!layer || m_stopIndex <= 0 || m_stopIndex >= layer->colorStops.size() - 1)
        return;
    const int index = m_stopIndex;
    m_stopIndex = index - 1;
    m_document->editSelected(tr("Remove gradient color"), [index](Layer &l) { l.colorStops.removeAt(index); });
}

void GradientEditor::chooseColor()
{
    const auto *layer = m_document->selectedLayer();
    if (!layer || m_stopIndex < 0 || m_stopIndex >= layer->colorStops.size())
        return;
    const int index = m_stopIndex;
    const auto layerId = layer->id;
    const auto stops = layer->colorStops;
    const QColor color = QColorDialog::getColor(layer->colorStops[index].second,
        this, tr("Gradient color"), QColorDialog::ShowAlphaChannel);
    layer = m_document->selectedLayer();
    if (color.isValid() && layer && layer->id == layerId && layer->colorStops == stops)
        m_document->editSelected(tr("Change paint color"), [index, color](Layer &l) {
            if (l.gradient == GradientKind::Solid) l.colorStops = {{0.0, color}, {1.0, color}};
            else l.colorStops[index].second = color;
        });
}

} // namespace artgui
