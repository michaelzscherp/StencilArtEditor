#include "postprocesseditor.h"

#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace artgui {
namespace {
void swatch(QPushButton *button, const QColor &color)
{
    button->setToolTip(color.name());
    button->setStyleSheet(QString("background-color: %1; color: %2;")
        .arg(color.name(), color.lightness() > 140 ? "#111111" : "#ffffff"));
}
}

PostprocessEditor::PostprocessEditor(Document *document, QWidget *parent)
    : QWidget(parent), m_document(document)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *hint = new QLabel(tr("Input: all visible artwork before this step in history."), this);
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto *form = new QFormLayout;
    layout->addLayout(form);
    const auto combo = [this](QFormLayout *target, const QString &label, const QString &name,
                              const QStringList &items, auto setter) {
        auto *field = new QComboBox(this);
        field->setObjectName(name);
        field->addItems(items);
        target->addRow(label, field);
        connect(field, qOverload<int>(&QComboBox::currentIndexChanged), this, [this, setter](int value) {
            edit(tr("Change postprocess"), [setter, value](PostprocessSettings &s) { setter(s, value); });
        });
        return field;
    };
    m_kind = combo(form, tr("Effect"), "postprocessKind", {tr("Dithering"), tr("Color dots")},
        [](PostprocessSettings &s, int v) { s.kind = PostprocessKind(v); });
    m_cell = new QSpinBox(this);
    m_cell->setObjectName("postprocessCellSize");
    m_cell->setRange(1, 128);
    m_cell->setSuffix(tr(" px"));
    m_cell->setKeyboardTracking(false);
    m_cell->setToolTip(tr("1 samples every pixel. Larger values group pixels into cells."));
    form->addRow(tr("Cell size"), m_cell);
    connect(m_cell, qOverload<int>(&QSpinBox::valueChanged), this, [this](int value) {
        edit(tr("Change postprocess sampling"), [value](PostprocessSettings &s) { s.cellSize = value; });
    });

    m_dither = new QGroupBox(tr("Dithering"), this);
    m_ditherForm = new QFormLayout(m_dither);
    m_algorithm = combo(m_ditherForm, tr("Method"), "postprocessAlgorithm", {tr("Ordered (4 × 4)"), tr("Floyd–Steinberg")},
        [](PostprocessSettings &s, int v) { s.algorithm = DitherAlgorithm(v); });
    m_palette = combo(m_ditherForm, tr("Colors"), "postprocessPalette", {tr("RGB"), tr("Monochrome / two colors")},
        [](PostprocessSettings &s, int v) { s.monochrome = v == 1; });
    m_levels = new QSpinBox(m_dither);
    m_levels->setObjectName("postprocessLevels");
    m_levels->setRange(2, 16);
    m_levels->setKeyboardTracking(false);
    m_ditherForm->addRow(tr("Levels per channel"), m_levels);
    connect(m_levels, qOverload<int>(&QSpinBox::valueChanged), this, [this](int value) {
        edit(tr("Change dither levels"), [value](PostprocessSettings &s) { s.levels = value; });
    });
    m_dark = new QPushButton(tr("Change color…"), m_dither);
    m_light = new QPushButton(tr("Change color…"), m_dither);
    m_dark->setObjectName("postprocessDark");
    m_light->setObjectName("postprocessLight");
    m_ditherForm->addRow(tr("Dark color"), m_dark);
    m_ditherForm->addRow(tr("Light color"), m_light);
    connect(m_dark, &QPushButton::clicked, this, [this] { chooseColor(-1); });
    connect(m_light, &QPushButton::clicked, this, [this] { chooseColor(-2); });
    layout->addWidget(m_dither);

    m_dots = new QGroupBox(tr("Color separation"), this);
    auto *dotLayout = new QVBoxLayout(m_dots);
    auto *dotForm = new QFormLayout;
    dotLayout->addLayout(dotForm);
    m_separation = combo(dotForm, tr("Base colors"), "postprocessSeparation", {tr("RGB (light)"), tr("CMYK (print)")},
        [](PostprocessSettings &s, int v) { setColorSeparation(s, ColorSeparation(v)); });
    m_separation->setToolTip(tr("RGB starts with Screen on black. CMYK starts with Multiply on white. Customize the ink colors below."));
    m_shape = combo(dotForm, tr("Dot shape"), "postprocessDotShape", {tr("Circle"), tr("Square")},
        [](PostprocessSettings &s, int v) { s.shape = DotShape(v); });
    m_tone = combo(dotForm, tr("Tone through"), "postprocessDotTone", {tr("Dot area"), tr("Dot opacity")},
        [](PostprocessSettings &s, int v) { s.tone = DotTone(v); });
    m_size = new QDoubleSpinBox(m_dots);
    m_size->setObjectName("postprocessDotSize");
    m_size->setRange(10, 200);
    m_size->setDecimals(1);
    m_size->setSuffix(tr(" %"));
    m_size->setKeyboardTracking(false);
    dotForm->addRow(tr("Dot size"), m_size);
    connect(m_size, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double value) {
        edit(tr("Change dot size"), [value](PostprocessSettings &s) { s.dotSize = value; });
    });
    m_blend = combo(dotForm, tr("Ink blend"), "postprocessInkBlend",
        {tr("Screen"), tr("Multiply"), tr("Add"), tr("Normal"), tr("Overlay"), tr("Difference"), tr("Darken"), tr("Lighten")},
        [](PostprocessSettings &s, int v) { s.inkBlend = InkBlend(v); });
    m_paper = new QPushButton(tr("Change color…"), m_dots);
    m_paper->setObjectName("postprocessPaper");
    dotForm->addRow(tr("Paper / background"), m_paper);
    connect(m_paper, &QPushButton::clicked, this, [this] { chooseColor(-3); });
    auto *channels = new QGridLayout;
    dotLayout->addLayout(channels);
    for (int i = 0; i < 4; ++i) {
        m_channels[i] = new QLabel(m_dots);
        m_inks[i] = new QPushButton(tr("Change ink…"), m_dots);
        m_inks[i]->setObjectName(QString("postprocessInk%1").arg(i));
        channels->addWidget(m_channels[i], i * 2, 0);
        channels->addWidget(m_inks[i], i * 2, 1, 1, 2);
        connect(m_inks[i], &QPushButton::clicked, this, [this, i] { chooseColor(i); });
        const auto offset = [this, i, channels](bool horizontal) {
            auto *field = new QDoubleSpinBox(m_dots);
            field->setObjectName(QString("postprocessOffset%1%2").arg(horizontal ? "X" : "Y").arg(i));
            field->setRange(-1024, 1024);
            field->setDecimals(2);
            field->setSingleStep(0.25);
            field->setSuffix(tr(" px"));
            field->setPrefix(horizontal ? tr("X: ") : tr("Y: "));
            field->setKeyboardTracking(false);
            channels->addWidget(field, i * 2 + 1, horizontal ? 1 : 2);
            connect(field, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this, i, horizontal](double value) {
                edit(tr("Offset color channel"), [i, horizontal, value](PostprocessSettings &s) {
                    if (horizontal) s.offsets[i].setX(value);
                    else s.offsets[i].setY(value);
                });
            });
            return field;
        };
        m_offsetX[i] = offset(true);
        m_offsetY[i] = offset(false);
    }
    layout->addWidget(m_dots);
    connect(document, &Document::changed, this, &PostprocessEditor::refresh);
    connect(document, &Document::historySelectionChanged, this, &PostprocessEditor::refresh);
    refresh();
}

void PostprocessEditor::edit(const QString &description, const std::function<void(PostprocessSettings &)> &setter)
{
    const auto *layer = m_document->selectedLayer();
    if (m_refreshing || !layer || layer->kind != LayerKind::Postprocess) return;
    m_document->editSelected(description, [setter](Layer &l) { setter(l.postprocess); });
}

void PostprocessEditor::refresh()
{
    const auto *layer = m_document->selectedLayer();
    setEnabled(layer && layer->kind == LayerKind::Postprocess);
    if (!layer || layer->kind != LayerKind::Postprocess) return;
    m_refreshing = true;
    const auto &s = layer->postprocess;
    m_kind->setCurrentIndex(int(s.kind));
    m_cell->setValue(s.cellSize);
    m_dither->setVisible(s.kind == PostprocessKind::Dither);
    m_dots->setVisible(s.kind == PostprocessKind::ColorDots);
    m_algorithm->setCurrentIndex(int(s.algorithm));
    m_palette->setCurrentIndex(s.monochrome ? 1 : 0);
    m_levels->setValue(s.levels);
    for (auto *field : {m_dark, m_light}) {
        field->setVisible(s.monochrome);
        m_ditherForm->labelForField(field)->setVisible(s.monochrome);
    }
    swatch(m_dark, s.dark);
    swatch(m_light, s.light);
    m_separation->setCurrentIndex(int(s.separation));
    m_shape->setCurrentIndex(int(s.shape));
    m_tone->setCurrentIndex(int(s.tone));
    m_size->setValue(s.dotSize);
    m_blend->setCurrentIndex(int(s.inkBlend));
    swatch(m_paper, s.paper);
    const QStringList names = s.separation == ColorSeparation::RGB ? QStringList{tr("R"), tr("G"), tr("B"), tr("K")} :
                                                                 QStringList{tr("C"), tr("M"), tr("Y"), tr("K")};
    for (int i = 0; i < 4; ++i) {
        const bool visible = s.separation == ColorSeparation::CMYK || i < 3;
        m_channels[i]->setText(names[i]);
        m_channels[i]->setVisible(visible);
        m_inks[i]->setVisible(visible);
        m_offsetX[i]->setVisible(visible);
        m_offsetY[i]->setVisible(visible);
        m_offsetX[i]->setValue(s.offsets[i].x());
        m_offsetY[i]->setValue(s.offsets[i].y());
        swatch(m_inks[i], s.inks[i]);
    }
    m_refreshing = false;
}

void PostprocessEditor::chooseColor(int channel)
{
    const auto *layer = m_document->selectedLayer();
    if (!layer || layer->kind != LayerKind::Postprocess) return;
    const auto id = layer->id;
    const auto &s = layer->postprocess;
    const QColor initial = channel >= 0 ? s.inks[channel] : channel == -1 ? s.dark : channel == -2 ? s.light : s.paper;
    const QColor color = QColorDialog::getColor(initial, this, tr("Postprocess color"));
    layer = m_document->selectedLayer();
    if (!color.isValid() || !layer || layer->id != id) return;
    edit(tr("Change postprocess color"), [channel, color](PostprocessSettings &settings) {
        if (channel >= 0) settings.inks[channel] = color;
        else if (channel == -1) settings.dark = color;
        else if (channel == -2) settings.light = color;
        else settings.paper = color;
    });
}

} // namespace artgui
