#include "passepartouteditor.h"

#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

namespace artgui {

PassepartoutEditor::PassepartoutEditor(Document *document, QWidget *parent)
    : QWidget(parent), m_document(document)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *hint = new QLabel(tr("The border covers the artwork at the edges; its opening reveals the layers underneath. Set each margin independently."), this);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    m_form = new QFormLayout;
    layout->addLayout(m_form);
    m_units = new QComboBox(this);
    m_units->setObjectName("passepartoutUnits");
    m_units->addItems({tr("Pixels"), tr("Millimeters")});
    m_form->addRow(tr("Units"), m_units);
    m_physicalWidth = new QDoubleSpinBox(this);
    m_physicalWidth->setObjectName("passepartoutPhysicalWidth");
    m_physicalWidth->setRange(0, 1000000);
    m_physicalWidth->setDecimals(1);
    m_physicalWidth->setSuffix(tr(" mm"));
    m_physicalWidth->setSpecialValueText(tr("Not set"));
    m_physicalWidth->setKeyboardTracking(false);
    m_form->addRow(tr("Canvas physical width"), m_physicalWidth);
    const auto margin = [this](const QString &label, const QString &name, auto setter) {
        auto *field = new QDoubleSpinBox(this);
        field->setObjectName(name);
        field->setDecimals(2);
        field->setKeyboardTracking(false);
        m_form->addRow(label, field);
        connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this, setter](double value) {
            const qreal factor = unitsPerPixel();
            if (m_refreshing || factor <= 0) return;
            m_document->editSelected(tr("Change passepartout margin"), [setter, value, factor](Layer &layer) {
                setter(layer.passepartoutMargins, value / factor);
            });
        });
        return field;
    };
    m_left = margin(tr("Left"), "passepartoutLeft", [](QMarginsF &m, qreal v) { m.setLeft(v); });
    m_top = margin(tr("Top"), "passepartoutTop", [](QMarginsF &m, qreal v) { m.setTop(v); });
    m_right = margin(tr("Right"), "passepartoutRight", [](QMarginsF &m, qreal v) { m.setRight(v); });
    m_bottom = margin(tr("Bottom"), "passepartoutBottom", [](QMarginsF &m, qreal v) { m.setBottom(v); });
    m_color = new QPushButton(tr("Change color…"), this);
    m_color->setObjectName("passepartoutColor");
    m_form->addRow(tr("Border color"), m_color);
    m_opening = new QLabel(this);
    m_opening->setObjectName("passepartoutOpening");
    m_opening->setWordWrap(true);
    layout->addWidget(m_opening);
    connect(m_units, qOverload<int>(&QComboBox::currentIndexChanged), this, &PassepartoutEditor::refresh);
    connect(m_physicalWidth, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double value) {
        if (!m_refreshing) m_document->setPhysicalWidthMm(value);
    });
    connect(m_color, &QPushButton::clicked, this, &PassepartoutEditor::chooseColor);
    connect(document, &Document::changed, this, &PassepartoutEditor::refresh);
    connect(document, &Document::historySelectionChanged, this, &PassepartoutEditor::refresh);
    refresh();
}

qreal PassepartoutEditor::unitsPerPixel() const
{
    const auto *layer = m_document->selectedLayer();
    if (!layer) return 0;
    return layer->scale * (m_units->currentIndex() == 1 ?
        m_document->state().physicalWidthMm / m_document->state().canvasSize.width() : 1.0);
}

void PassepartoutEditor::refresh()
{
    const auto *layer = m_document->selectedLayer();
    setEnabled(layer && layer->kind == LayerKind::Passepartout);
    if (!layer || layer->kind != LayerKind::Passepartout) return;
    m_refreshing = true;
    const bool millimeters = m_units->currentIndex() == 1;
    m_physicalWidth->setVisible(millimeters);
    m_form->labelForField(m_physicalWidth)->setVisible(millimeters);
    m_physicalWidth->setValue(m_document->state().physicalWidthMm);
    const qreal factor = unitsPerPixel();
    const auto &m = layer->passepartoutMargins;
    const auto update = [factor, millimeters](QDoubleSpinBox *field, qreal value, qreal maximum) {
        field->setEnabled(factor > 0);
        field->setRange(0, std::floor(qMax(0.0, maximum * factor) * 100.0) / 100.0);
        field->setSuffix(millimeters ? tr(" mm") : tr(" px"));
        field->setValue(value * factor);
    };
    update(m_left, m.left(), layer->size.width() - m.right() - 1);
    update(m_right, m.right(), layer->size.width() - m.left() - 1);
    update(m_top, m.top(), layer->size.height() - m.bottom() - 1);
    update(m_bottom, m.bottom(), layer->size.height() - m.top() - 1);
    const QColor color = layer->passepartoutColor;
    m_color->setToolTip(color.name(QColor::HexArgb));
    m_color->setStyleSheet(QString("background-color: %1; color: %2;")
        .arg(color.name(), color.lightness() > 140 ? "#111111" : "#ffffff"));
    m_opening->setText(millimeters && factor <= 0 ? tr("Set the canvas physical width to enter margins in millimeters.") :
        tr("Outer size: %1 × %2 %3. Opening: %4 × %5 %3.")
            .arg(layer->size.width() * factor, 0, 'f', 2)
            .arg(layer->size.height() * factor, 0, 'f', 2)
            .arg(millimeters ? tr("mm") : tr("px"))
            .arg((layer->size.width() - m.left() - m.right()) * factor, 0, 'f', 2)
            .arg((layer->size.height() - m.top() - m.bottom()) * factor, 0, 'f', 2));
    m_refreshing = false;
}

void PassepartoutEditor::chooseColor()
{
    const auto *layer = m_document->selectedLayer();
    if (!layer || layer->kind != LayerKind::Passepartout) return;
    const auto id = layer->id;
    const QColor color = QColorDialog::getColor(layer->passepartoutColor, this, tr("Passepartout color"), QColorDialog::ShowAlphaChannel);
    layer = m_document->selectedLayer();
    if (color.isValid() && layer && layer->id == id)
        m_document->editSelected(tr("Change passepartout color"), [color](Layer &l) { l.passepartoutColor = color; });
}

} // namespace artgui
