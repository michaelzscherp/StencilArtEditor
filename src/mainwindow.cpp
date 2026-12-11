#include "mainwindow.h"
#include "canvasview.h"
#include "projectio.h"
#include "renderer.h"
#include "gradienteditor.h"
#include "historypanel.h"
#include "passepartouteditor.h"
#include "postprocesseditor.h"
#include "toolicons.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCheckBox>
#include <QCloseEvent>
#include <QColorDialog>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFontDatabase>
#include <QGroupBox>
#include <QImageReader>
#include <QImageWriter>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStatusBar>
#include <QSvgRenderer>
#include <QToolBar>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <algorithm>
#include <array>

namespace artgui {
namespace {

const QString imageFilter = QStringLiteral("Images (*.png *.jpg *.jpeg *.bmp *.webp *.tif *.tiff *.svg);;All files (*)");

QImage readImage(const QString &path, const QSize &svgSize, QString *error)
{
    if (QFileInfo(path).suffix().compare("svg", Qt::CaseInsensitive) == 0) {
        QSvgRenderer svg(path);
        if (!svg.isValid()) {
            *error = QObject::tr("Invalid SVG file.");
            return {};
        }
        const QSize size = svgSize.isValid() ? svgSize : svg.defaultSize();
        if (!validImageSize(size)) {
            *error = QObject::tr("Unsupported SVG size.");
            return {};
        }
        QImage image(size, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        svg.render(&painter, QRectF(QPointF(0, 0), QSizeF(size)));
        return image;
    }
    QImageReader reader(path);
    reader.setAutoTransform(true);
    if (!validImageSize(reader.size())) {
        *error = QObject::tr("Unsupported image size. Use at most 16,384 pixels per side and 64 megapixels.");
        return {};
    }
    QImage image = reader.read();
    if (image.isNull())
        *error = reader.errorString();
    return image;
}

QDoubleSpinBox *number(QWidget *parent, double minimum, double maximum,
                       int decimals = 1, const QString &suffix = {})
{
    auto *spin = new QDoubleSpinBox(parent);
    spin->setRange(minimum, maximum);
    spin->setDecimals(decimals);
    spin->setSuffix(suffix);
    spin->setKeyboardTracking(false);
    return spin;
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent), m_document(this), m_canvas(new CanvasView(&m_document, this))
{
    setObjectName("mainWindow");
    m_canvas->setObjectName("canvas");
    setCentralWidget(m_canvas);
    resize(1280, 860);
    setMinimumSize(800, 600);
    buildActions();
    buildPanels();
    connect(&m_document, &Document::changed, this, &MainWindow::refreshProperties);
    connect(&m_document, &Document::historySelectionChanged, this, &MainWindow::refreshProperties);
    connect(m_document.undoStack(), &QUndoStack::cleanChanged, this, &MainWindow::refreshTitle);
    connect(m_canvas, &CanvasView::imagesDropped, this, &MainWindow::importImages);
    refreshProperties();
    refreshTitle();
    statusBar()->showMessage(tr("Painting history runs from top to bottom. Edit or reorder steps to change the painting."));
    connect(&m_document, &Document::operationRejected, this, [this](const QString &message) { statusBar()->showMessage(message, 8000); });
}

void MainWindow::buildActions()
{
    auto *file = menuBar()->addMenu(tr("&File"));
    auto *edit = menuBar()->addMenu(tr("&Edit"));
    auto *layerMenu = menuBar()->addMenu(tr("&Layer"));
    auto *effectsMenu = menuBar()->addMenu(tr("&Effects"));
    auto *maskMenu = menuBar()->addMenu(tr("&Masks"));
    m_viewMenu = menuBar()->addMenu(tr("&View"));
    auto *toolbar = addToolBar(tr("Tools"));
    toolbar->setObjectName("toolsToolbar");
    toolbar->setMovable(false);
    toolbar->setToolButtonStyle(Qt::ToolButtonIconOnly);
    toolbar->setIconSize(QSize(24, 24));

    auto *newAction = file->addAction(tr("&New project…"), this, &MainWindow::newProject);
    newAction->setShortcut(QKeySequence::New);
    auto *openAction = file->addAction(tr("&Open project…"), this, &MainWindow::openProject);
    openAction->setShortcut(QKeySequence::Open);
    auto *saveAction = file->addAction(tr("&Save project"), this, [this] { save(); });
    saveAction->setShortcut(QKeySequence::Save);
    auto *saveAs = file->addAction(tr("Save project &as…"), this, [this] { save(true); });
    saveAs->setShortcut(QKeySequence::SaveAs);
    auto *resize = file->addAction(tr("Resize canvas / resolution…"), this, &MainWindow::resizeProject);
    resize->setObjectName("resizeCanvasAction");
    file->addSeparator();
    auto *importAction = file->addAction(tr("Import image…"), this, &MainWindow::importImageDialog);
    importAction->setIcon(toolIcon(ToolIcon::Import));
    importAction->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_I));
    toolbar->addAction(importAction);
    auto *exportAction = file->addAction(tr("Export PNG…"), this, &MainWindow::exportPng);
    exportAction->setIcon(toolIcon(ToolIcon::Export));
    exportAction->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_E));
    toolbar->addAction(exportAction);
    auto *recipeMenu = file->addMenu(tr("Painting recipe"));
    auto *viewRecipe = recipeMenu->addAction(tr("View recipe…"), this, &MainWindow::showRecipe);
    viewRecipe->setObjectName("showRecipeAction");
    auto *copyRecipe = recipeMenu->addAction(tr("Copy recipe"), this, [this] {
        QApplication::clipboard()->setText(buildRecipe(m_document.state()));
    });
    copyRecipe->setObjectName("copyRecipeAction");
    auto *recipe = recipeMenu->addAction(tr("Export recipe…"), this, &MainWindow::exportRecipe);
    recipe->setObjectName("exportStencilRecipeAction");
    file->addSeparator();
    file->addAction(tr("Quit"), this, &QWidget::close)->setShortcut(QKeySequence::Quit);

    auto *undo = m_document.undoStack()->createUndoAction(this, tr("Undo"));
    undo->setObjectName("undoAction");
    undo->setIcon(toolIcon(ToolIcon::Undo));
    undo->setShortcut(QKeySequence::Undo);
    edit->addAction(undo);
    auto *redo = m_document.undoStack()->createRedoAction(this, tr("Redo"));
    redo->setObjectName("redoAction");
    redo->setIcon(toolIcon(ToolIcon::Redo));
    redo->setShortcuts(QKeySequence::Redo);
    edit->addAction(redo);
    toolbar->addSeparator();
    toolbar->addAction(undo);
    toolbar->addAction(redo);

    auto *gradient = layerMenu->addAction(tr("Paint linear gradient"), this, [this] {
        m_document.addGradient(GradientKind::Linear);
        m_gradientToolAction->setChecked(true);
    });
    gradient->setObjectName("addGradientAction");
    gradient->setIcon(toolIcon(ToolIcon::LinearGradient));
    gradient->setToolTip(tr("Paint linear gradient — create a new layer using the placed stencils"));
    toolbar->addSeparator();
    toolbar->addAction(gradient);
    auto *radial = layerMenu->addAction(tr("Paint radial gradient"), this, [this] {
        m_document.addGradient(GradientKind::Radial);
        m_gradientToolAction->setChecked(true);
    });
    radial->setObjectName("addRadialGradientAction");
    radial->setIcon(toolIcon(ToolIcon::RadialGradient));
    radial->setToolTip(tr("Paint radial gradient — create a new layer using the placed stencils"));
    toolbar->addAction(radial);
    auto *fill = layerMenu->addAction(tr("Paint color fill…"), this, [this] {
        const auto color = QColorDialog::getColor(Qt::white, this, tr("Fill color"), QColorDialog::ShowAlphaChannel);
        if (color.isValid()) m_document.addColorFill(color);
    });
    fill->setObjectName("addColorFillAction");
    fill->setIcon(toolIcon(ToolIcon::ColorFill));
    toolbar->addAction(fill);
    auto *passepartout = layerMenu->addAction(tr("Add passepartout"), &m_document, &Document::addPassepartout);
    passepartout->setObjectName("addPassepartoutAction");
    passepartout->setIcon(toolIcon(ToolIcon::Passepartout));
    passepartout->setToolTip(tr("Add passepartout — a border with a transparent opening and custom margins"));
    toolbar->addAction(passepartout);
    auto *dither = effectsMenu->addAction(tr("Add dithering"), this, [this] { m_document.addPostprocess(PostprocessKind::Dither); });
    dither->setObjectName("addDitherAction");
    dither->setIcon(toolIcon(ToolIcon::Dither));
    dither->setToolTip(tr("Add dithering — process the visible artwork before this history step"));
    auto *dots = effectsMenu->addAction(tr("Add color dots"), this, [this] { m_document.addPostprocess(PostprocessKind::ColorDots); });
    dots->setObjectName("addColorDotsAction");
    dots->setIcon(toolIcon(ToolIcon::ColorDots));
    dots->setToolTip(tr("Add color dots — separate the artwork into offset RGB or CMYK ink dots"));
    toolbar->addSeparator();
    toolbar->addAction(dither);
    toolbar->addAction(dots);
    toolbar->addSeparator();
    m_gradientToolAction = new QAction(tr("Position gradient"), this);
    m_gradientToolAction->setObjectName("gradientToolAction");
    m_gradientToolAction->setIcon(toolIcon(ToolIcon::GradientPlacement));
    m_gradientToolAction->setCheckable(true);
    m_gradientToolAction->setShortcut(QKeySequence(Qt::Key_G));
    m_gradientToolAction->setToolTip(tr("Position gradient (G) — drag the selected gradient's handles on the canvas"));
    connect(m_gradientToolAction, &QAction::toggled, m_canvas, &CanvasView::setGradientEditing);
    layerMenu->addAction(m_gradientToolAction);
    toolbar->addAction(m_gradientToolAction);
    auto *addMask = maskMenu->addAction(tr("Add stripe stencil"), this, [this] { m_document.addMask(); });
    addMask->setObjectName("addStripeMaskAction");
    addMask->setIcon(toolIcon(ToolIcon::Stencil));
    addMask->setToolTip(tr("Add stripe stencil — protect areas of the canvas from new paint"));
    toolbar->addAction(addMask);
    m_distortToolAction = new QAction(tr("Distort stencil"), this);
    m_distortToolAction->setObjectName("distortStencilToolAction");
    m_distortToolAction->setIcon(toolIcon(ToolIcon::DistortStencil));
    m_distortToolAction->setCheckable(true);
    m_distortToolAction->setShortcut(QKeySequence(Qt::Key_D));
    m_distortToolAction->setToolTip(tr("Distort stencil (D) — drag the corners of the selected stencil step in perspective"));
    connect(m_distortToolAction, &QAction::toggled, m_canvas, &CanvasView::setStencilDistortEditing);
    maskMenu->addAction(m_distortToolAction);
    toolbar->addAction(m_distortToolAction);
    // Both canvas tools consume left clicks; at most one is active.
    auto *canvasTools = new QActionGroup(this);
    canvasTools->setExclusionPolicy(QActionGroup::ExclusionPolicy::ExclusiveOptional);
    canvasTools->addAction(m_gradientToolAction);
    canvasTools->addAction(m_distortToolAction);
    auto *history = m_viewMenu->addAction(tr("Layers & painting history…"));
    history->setObjectName("showStencilHistoryAction");
    history->setIcon(toolIcon(ToolIcon::History));
    history->setToolTip(tr("Edit, reorder, duplicate or delete layers and stencil steps in one history"));
    auto *copyMask = maskMenu->addAction(tr("Duplicate mask"), &m_document, &Document::duplicateMask);
    auto *removeMask = maskMenu->addAction(tr("Lift stencil (keep paint layers)"), &m_document, &Document::removeMask);
    removeMask->setObjectName("removeCompositionMaskAction");
    const std::array<QAction *, 2> maskActions{copyMask, removeMask};
    const auto updateMaskActions = [this, maskActions] {
        const auto *step = m_document.selectedStep();
        const auto *mask = step && (step->kind == HistoryKind::StencilPlaced || step->kind == HistoryKind::StencilEdited) ?
            m_document.selectedMask() : nullptr;
        maskActions[0]->setEnabled(mask && m_document.state().masks.size() < 64);
        maskActions[1]->setEnabled(mask && std::any_of(m_document.state().masks.cbegin(), m_document.state().masks.cend(),
            [mask](const CompositionMask &active) { return active.id == mask->id; }));
        m_distortToolAction->setEnabled(mask != nullptr);
    };
    connect(&m_document, &Document::historySelectionChanged, this, updateMaskActions);
    updateMaskActions();

    auto *mask = layerMenu->addAction(tr("Apply image stencil to layer…"), this, &MainWindow::applyMask);
    auto *clearLayerMasks = layerMenu->addAction(tr("Remove layer stencils"), this, [this] {
        m_document.editSelected(tr("Remove layer stencils"), [](Layer &layer) {
            layer.mask = {};
            layer.pattern.kind = PatternKind::None;
            layer.paintedStencils.clear();
        });
    });
    edit->addSeparator();
    auto *duplicate = edit->addAction(tr("Duplicate selected step"), &m_document, &Document::duplicateHistoryStep);
    duplicate->setObjectName("duplicateHistoryStepAction");
    duplicate->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_D));
    auto *remove = edit->addAction(tr("Delete selected step"), this, [this] {
        m_document.removeHistoryStep(m_document.state().selectedStepId);
    });
    remove->setObjectName("deleteHistoryStepAction");
    remove->setShortcut(QKeySequence::Delete);
    auto *fit = m_viewMenu->addAction(tr("Fit canvas"), m_canvas, &CanvasView::fitCanvas);
    fit->setIcon(toolIcon(ToolIcon::FitCanvas));
    fit->setShortcut(QKeySequence(Qt::Key_F));
    toolbar->addSeparator();
    toolbar->addAction(fit);

    const auto updateSelectionActions = [this, mask, clearLayerMasks, duplicate, remove] {
        const auto *step = m_document.selectedStep();
        const bool paint = step && step->hasPaint && m_document.selectedLayer();
        mask->setEnabled(paint && step->paint.kind != LayerKind::Postprocess);
        clearLayerMasks->setEnabled(paint && step->paint.kind != LayerKind::Postprocess);
        duplicate->setEnabled(step && (paint ? m_document.state().layers.size() < 256 :
            step->kind != HistoryKind::StencilLifted && m_document.state().masks.size() < 64));
        remove->setEnabled(step);
        m_gradientToolAction->setEnabled(paint && step->paint.kind == LayerKind::Gradient &&
                                        step->paint.gradient != GradientKind::Solid);
    };
    connect(&m_document, &Document::historySelectionChanged, this, updateSelectionActions);
    updateSelectionActions();
}

void MainWindow::buildPanels()
{
    auto *dock = new QDockWidget(tr("Layers & painting history"), this);
    dock->setObjectName("stencilHistoryDock");
    dock->setMinimumWidth(360);
    auto *historyPanel = new HistoryPanel(&m_document, dock);
    dock->setWidget(historyPanel);
    addDockWidget(Qt::RightDockWidgetArea, dock);
    connect(historyPanel, &HistoryPanel::overlayVisibilityChanged, m_canvas, &CanvasView::setShowStencilOverlay);
    connect(findChild<QAction *>("showStencilHistoryAction"), &QAction::triggered, this, [dock] {
        dock->show();
        dock->raise();
    });
    for (const auto *name : {"addStripeMaskAction", "addGradientAction", "addRadialGradientAction", "addColorFillAction", "addPassepartoutAction", "addDitherAction", "addColorDotsAction"})
        connect(findChild<QAction *>(name), &QAction::triggered, this, [dock] { dock->show(); dock->raise(); });

    auto *panel = historyPanel->paintEditor();
    auto *layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);

    m_properties = new QGroupBox(tr("Selected layer"), panel);
    auto *form = new QFormLayout(m_properties);
    m_layerPlacement = new QLabel(m_properties);
    m_layerPlacement->setObjectName("layerPlacementInfo");
    m_layerPlacement->setWordWrap(true);
    form->addRow(tr("Paint step"), m_layerPlacement);
    m_opacity = number(m_properties, 0, 100, 0, tr(" %"));
    m_opacity->setObjectName("layerOpacity");
    form->addRow(tr("Opacity"), m_opacity);
    m_blend = new QComboBox(m_properties);
    m_blend->setObjectName("layerBlend");
    m_blend->addItems({tr("Normal"), tr("Multiply"), tr("Screen"), tr("Overlay")});
    form->addRow(tr("Blend"), m_blend);
    m_x = number(m_properties, -1000000, 1000000);
    m_y = number(m_properties, -1000000, 1000000);
    m_scale = number(m_properties, 0.1, 10000, 1, tr(" %"));
    m_rotation = number(m_properties, -360, 360, 1, tr("°"));
    m_x->setObjectName("layerX");
    m_y->setObjectName("layerY");
    m_scale->setObjectName("layerScale");
    m_rotation->setObjectName("layerRotation");
    form->addRow(tr("X"), m_x);
    form->addRow(tr("Y"), m_y);
    form->addRow(tr("Scale"), m_scale);
    form->addRow(tr("Rotation"), m_rotation);
    m_maskLabel = new QLabel(m_properties);
    m_maskLabel->setWordWrap(true);
    m_maskLabel->setObjectName("layerStencilInfo");
    m_maskLabel->setTextFormat(Qt::PlainText);
    form->addRow(tr("Stencils used"), m_maskLabel);
    layout->addWidget(m_properties);

    m_gradientProperties = new QGroupBox(tr("Gradient / color fill"), panel);
    auto *gradientForm = new QVBoxLayout(m_gradientProperties);
    m_gradientEditor = new GradientEditor(&m_document, m_gradientProperties);
    gradientForm->addWidget(m_gradientEditor);
    connect(m_gradientEditor, &GradientEditor::placementRequested, this, [this] {
        m_gradientToolAction->setChecked(true);
    });
    layout->insertWidget(layout->indexOf(m_properties), m_gradientProperties);

    m_passepartoutProperties = new QGroupBox(tr("Passepartout"), panel);
    auto *passepartoutForm = new QVBoxLayout(m_passepartoutProperties);
    passepartoutForm->addWidget(new PassepartoutEditor(&m_document, m_passepartoutProperties));
    layout->insertWidget(layout->indexOf(m_properties), m_passepartoutProperties);

    m_postprocessProperties = new QGroupBox(tr("Postprocess"), panel);
    auto *postprocessForm = new QVBoxLayout(m_postprocessProperties);
    postprocessForm->addWidget(new PostprocessEditor(&m_document, m_postprocessProperties));
    layout->insertWidget(layout->indexOf(m_properties), m_postprocessProperties);

    m_patternProperties = new QGroupBox(tr("Layer stencil (older projects)"), panel);
    auto *patternForm = new QFormLayout(m_patternProperties);
    m_patternKind = new QComboBox(m_patternProperties);
    m_patternKind->setObjectName("patternKind");
    m_patternKind->addItems({tr("None"), tr("Stripes"), tr("Rings"), tr("Waves")});
    patternForm->addRow(tr("Pattern"), m_patternKind);
    const auto pixels = tr(" px");
    m_patternSpacing = number(m_patternProperties, 2, 2048, 1, pixels);
    m_patternSpacing->setObjectName("patternSpacing");
    m_patternSpacing->setToolTip(tr("Distance between repeating bands in layer pixels"));
    m_patternThickness = number(m_patternProperties, 0.5, 2048, 1, pixels);
    m_patternThickness->setObjectName("patternThickness");
    m_patternAngle = number(m_patternProperties, -360, 360, 1, tr("°"));
    m_patternAngle->setObjectName("patternAngle");
    m_patternAngle->setSingleStep(0.1);
    m_patternOffsetX = number(m_patternProperties, -1000000, 1000000, 1, pixels);
    m_patternOffsetY = number(m_patternProperties, -1000000, 1000000, 1, pixels);
    m_waveAmplitude = number(m_patternProperties, 0, 2048, 1, pixels);
    m_waveLength = number(m_patternProperties, 2, 4096, 1, pixels);
    m_patternInverted = new QCheckBox(tr("Swap bands and gaps"), m_patternProperties);
    patternForm->addRow(tr("Spacing"), m_patternSpacing);
    patternForm->addRow(tr("Thickness"), m_patternThickness);
    patternForm->addRow(tr("Rotation"), m_patternAngle);
    patternForm->addRow(tr("Offset X"), m_patternOffsetX);
    patternForm->addRow(tr("Offset Y"), m_patternOffsetY);
    patternForm->addRow(tr("Wave height"), m_waveAmplitude);
    patternForm->addRow(tr("Wavelength"), m_waveLength);
    patternForm->addRow(m_patternInverted);
    auto *patternHint = new QLabel(tr("Overlap two patterned layers and slightly change rotation or spacing to explore moiré effects. An imported stencil clips the pattern too."), m_patternProperties);
    patternHint->setWordWrap(true);
    patternForm->addRow(patternHint);
    layout->addWidget(m_patternProperties);
    layout->addStretch();
    const auto bindNumber = [this](QDoubleSpinBox *spin, const QString &description, auto setter) {
        connect(spin, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
                [this, description, setter](double value) {
            if (!m_refreshing)
                m_document.editSelected(description, [setter, value](Layer &layer) { setter(layer, value); });
        });
    };
    bindNumber(m_opacity, tr("Change opacity"), [](Layer &l, double v) { l.opacity = v / 100.0; });
    bindNumber(m_x, tr("Move layer"), [](Layer &l, double v) { l.position.setX(v); });
    bindNumber(m_y, tr("Move layer"), [](Layer &l, double v) { l.position.setY(v); });
    bindNumber(m_scale, tr("Scale layer"), [](Layer &l, double v) { l.scale = v / 100.0; });
    bindNumber(m_rotation, tr("Rotate layer"), [](Layer &l, double v) { l.rotation = v; });
    bindNumber(m_patternSpacing, tr("Change pattern spacing"), [](Layer &l, double v) {
        l.pattern.spacing = v;
        l.pattern.thickness = std::min(l.pattern.thickness, v);
    });
    bindNumber(m_patternThickness, tr("Change pattern thickness"), [](Layer &l, double v) { l.pattern.thickness = v; });
    bindNumber(m_patternAngle, tr("Rotate pattern"), [](Layer &l, double v) { l.pattern.angle = v; });
    bindNumber(m_patternOffsetX, tr("Offset pattern"), [](Layer &l, double v) { l.pattern.offsetX = v; });
    bindNumber(m_patternOffsetY, tr("Offset pattern"), [](Layer &l, double v) { l.pattern.offsetY = v; });
    bindNumber(m_waveAmplitude, tr("Change wave height"), [](Layer &l, double v) { l.pattern.amplitude = v; });
    bindNumber(m_waveLength, tr("Change wavelength"), [](Layer &l, double v) { l.pattern.wavelength = v; });
    connect(m_patternKind, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int value) {
        if (!m_refreshing)
            m_document.editSelected(tr("Change stencil pattern"), [value](Layer &l) { l.pattern.kind = PatternKind(value); });
    });
    connect(m_patternInverted, &QCheckBox::toggled, this, [this](bool checked) {
        if (!m_refreshing)
            m_document.editSelected(tr("Invert pattern"), [checked](Layer &l) { l.pattern.inverted = checked; });
    });
    connect(m_blend, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int value) {
        if (!m_refreshing)
            m_document.editSelected(tr("Change blend mode"), [value](Layer &l) { l.blend = BlendMode(value); });
    });
}

void MainWindow::refreshProperties()
{
    m_refreshing = true;
    const auto *layer = m_document.selectedLayer();
    m_properties->setEnabled(layer != nullptr);
    m_patternProperties->setEnabled(layer != nullptr);
    m_patternProperties->setVisible(layer && layer->pattern.kind != PatternKind::None);
    m_gradientProperties->setVisible(layer && layer->kind == LayerKind::Gradient);
    m_passepartoutProperties->setVisible(layer && layer->kind == LayerKind::Passepartout);
    const bool postprocess = layer && layer->kind == LayerKind::Postprocess;
    m_postprocessProperties->setVisible(postprocess);
    m_properties->setTitle(postprocess ? tr("Strength / blend") : tr("Selected layer"));
    auto *form = qobject_cast<QFormLayout *>(m_properties->layout());
    qobject_cast<QLabel *>(form->labelForField(m_opacity))->setText(postprocess ? tr("Strength") : tr("Opacity"));
    for (auto *field : {m_x, m_y, m_scale, m_rotation}) {
        field->setVisible(!postprocess);
        form->labelForField(field)->setVisible(!postprocess);
    }
    m_maskLabel->setVisible(!postprocess);
    form->labelForField(m_maskLabel)->setVisible(!postprocess);
    if (layer) {
        const int step = layerCreationStep(m_document.state(), layer->id);
        m_layerPlacement->setText(step > 0 ? tr("%1 in painting history").arg(historyStepLabel(step)) :
                                           tr("Earlier project; creation step unavailable"));
        m_opacity->setValue(layer->opacity * 100);
        m_blend->setCurrentIndex(int(layer->blend));
        m_x->setValue(layer->position.x());
        m_y->setValue(layer->position.y());
        m_scale->setValue(layer->scale * 100);
        m_rotation->setValue(layer->rotation);
        m_maskLabel->setText(layerStencilSummary(m_document.state(), *layer, false));
        m_maskLabel->setToolTip(layerStencilSummary(m_document.state(), *layer));
        const auto &pattern = layer->pattern;
        m_patternKind->setCurrentIndex(int(pattern.kind));
        m_patternSpacing->setValue(pattern.spacing);
        m_patternThickness->setMaximum(pattern.spacing);
        m_patternThickness->setValue(pattern.thickness);
        m_patternAngle->setValue(pattern.angle);
        m_patternOffsetX->setValue(pattern.offsetX);
        m_patternOffsetY->setValue(pattern.offsetY);
        m_waveAmplitude->setValue(pattern.amplitude);
        m_waveLength->setValue(pattern.wavelength);
        m_patternInverted->setChecked(pattern.inverted);
        const bool active = pattern.kind != PatternKind::None;
        for (auto *spin : {m_patternSpacing, m_patternThickness, m_patternOffsetX, m_patternOffsetY})
            spin->setEnabled(active);
        m_patternAngle->setEnabled(active && pattern.kind != PatternKind::Rings);
        m_patternInverted->setEnabled(active);
        m_waveAmplitude->setEnabled(pattern.kind == PatternKind::Waves);
        m_waveLength->setEnabled(pattern.kind == PatternKind::Waves);
    } else {
        m_layerPlacement->clear();
        m_maskLabel->clear();
    }
    m_refreshing = false;
}

void MainWindow::refreshTitle()
{
    setWindowTitle(QString("%1%2 — ArtGui")
        .arg(m_path.isEmpty() ? tr("Untitled") : QFileInfo(m_path).fileName(),
             m_document.undoStack()->isClean() ? QString{} : QStringLiteral(" *")));
}

bool MainWindow::confirmDiscard()
{
    if (m_document.undoStack()->isClean())
        return true;
    const auto result = QMessageBox::question(this, tr("Unsaved project"),
        tr("Save your changes before continuing?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (result == QMessageBox::Cancel)
        return false;
    return result == QMessageBox::Discard || save();
}

void MainWindow::newProject()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("New project"));
    auto *layout = new QFormLayout(&dialog);
    auto *width = new QSpinBox(&dialog);
    auto *height = new QSpinBox(&dialog);
    for (auto *spin : {width, height})
        spin->setRange(1, 16384);
    width->setValue(1200);
    height->setValue(800);
    layout->addRow(tr("Width (pixels)"), width);
    layout->addRow(tr("Height (pixels)"), height);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const QSize size(width->value(), height->value());
    if (!validImageSize(size)) {
        QMessageBox::warning(this, tr("Canvas too large"), tr("Use a canvas of at most 64 megapixels."));
        return;
    }
    if (!confirmDiscard())
        return;
    DocumentState state;
    state.canvasSize = size;
    m_path.clear();
    m_document.reset(state);
    refreshTitle();
    m_canvas->fitCanvas();
}

void MainWindow::resizeProject()
{
    QDialog dialog(this);
    dialog.setObjectName("resizeCanvasDialog");
    dialog.setWindowTitle(tr("Resize canvas / resolution"));
    auto *form = new QFormLayout(&dialog);
    const QSize original = m_document.state().canvasSize;
    auto *width = new QSpinBox(&dialog);
    auto *height = new QSpinBox(&dialog);
    width->setObjectName("resizeCanvasWidth");
    height->setObjectName("resizeCanvasHeight");
    for (auto *field : {width, height}) {
        field->setRange(1, 16384);
        field->setKeyboardTracking(false);
        field->setSuffix(tr(" px"));
    }
    width->setValue(original.width());
    height->setValue(original.height());
    form->addRow(tr("Width"), width);
    form->addRow(tr("Height"), height);
    auto *aspect = new QCheckBox(tr("Keep aspect ratio"), &dialog);
    aspect->setObjectName("resizeCanvasKeepAspect");
    aspect->setChecked(true);
    form->addRow(aspect);
    auto *mode = new QComboBox(&dialog);
    mode->setObjectName("resizeCanvasMode");
    mode->addItems({tr("Scale artwork to fit (keep proportions)"), tr("Keep artwork size (center on canvas)")});
    form->addRow(tr("Artwork"), mode);
    auto *hint = new QLabel(tr("Scaling preserves the artwork's proportions and centers it. Keeping its size adds or crops space around it. Layers, stencils and passepartouts remain editable."), &dialog);
    hint->setWordWrap(true);
    form->addRow(hint);
    auto *error = new QLabel(&dialog);
    error->setObjectName("resizeCanvasError");
    error->setWordWrap(true);
    form->addRow(error);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    const auto validate = [width, height, error, buttons] {
        const bool valid = validImageSize(QSize(width->value(), height->value()));
        buttons->button(QDialogButtonBox::Ok)->setEnabled(valid);
        error->setText(valid ? QString{} : tr("Use at most 64 megapixels and 16,384 pixels per side."));
    };
    connect(width, qOverload<int>(&QSpinBox::valueChanged), &dialog, [=](int value) {
        if (aspect->isChecked()) {
            const QSignalBlocker blocker(height);
            height->setValue(qRound(qreal(value) * original.height() / original.width()));
        }
        validate();
    });
    connect(height, qOverload<int>(&QSpinBox::valueChanged), &dialog, [=](int value) {
        if (aspect->isChecked()) {
            const QSignalBlocker blocker(width);
            width->setValue(qRound(qreal(value) * original.width() / original.height()));
        }
        validate();
    });
    connect(aspect, &QCheckBox::toggled, &dialog, [=](bool checked) {
        if (checked) height->setValue(qRound(qreal(width->value()) * original.height() / original.width()));
        validate();
    });
    connect(&m_document, &Document::operationRejected, &dialog, [error](const QString &message) { error->setText(message); });
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        if (m_document.resizeCanvas(QSize(width->value(), height->value()), mode->currentIndex() == 0)) {
            m_canvas->fitCanvas();
            dialog.accept();
        }
    });
    dialog.exec();
}

void MainWindow::openProject()
{
    const QString path = QFileDialog::getOpenFileName(this, tr("Open project"), {}, tr("ArtGui project (*.artgui)"));
    if (path.isEmpty())
        return;
    DocumentState state;
    QString error;
    if (!loadProject(path, &state, &error)) {
        QMessageBox::warning(this, tr("Cannot open project"), error);
        return;
    }
    if (!confirmDiscard())
        return;
    m_path = path;
    m_document.reset(state);
    refreshTitle();
    m_canvas->fitCanvas();
}

bool MainWindow::save(bool choosePath)
{
    QString path = m_path;
    if (path.isEmpty() || choosePath) {
        path = QFileDialog::getSaveFileName(this, tr("Save project"), path, tr("ArtGui project (*.artgui)"));
        if (path.isEmpty())
            return false;
        if (!path.endsWith(".artgui", Qt::CaseInsensitive))
            path += ".artgui";
    }
    QString error;
    if (!saveProject(path, m_document.state(), &error)) {
        QMessageBox::warning(this, tr("Cannot save project"), error);
        return false;
    }
    m_path = path;
    m_document.undoStack()->setClean();
    refreshTitle();
    statusBar()->showMessage(tr("Saved %1").arg(path), 5000);
    return true;
}

void MainWindow::importImageDialog()
{
    importImages(QFileDialog::getOpenFileNames(this, tr("Import images"), {}, imageFilter));
}

void MainWindow::importImages(const QStringList &paths)
{
    QStringList failures;
    for (const auto &path : paths) {
        if (m_document.state().layers.size() >= 256) {
            failures.append(tr("Maximum of 256 layers reached."));
            break;
        }
        QString error;
        const auto image = readImage(path, {}, &error);
        if (image.isNull())
            failures.append(QFileInfo(path).fileName() + ": " + error);
        else
            m_document.addImage(image, QFileInfo(path).completeBaseName());
    }
    if (!failures.isEmpty())
        QMessageBox::warning(this, tr("Some images could not be imported"), failures.join('\n'));
}

void MainWindow::applyMask()
{
    const auto *selected = m_document.selectedLayer();
    if (!selected)
        return;
    const QSize size = selected->size;
    const QString path = QFileDialog::getOpenFileName(this, tr("Choose stencil (transparent PNG or SVG)"), {}, imageFilter);
    if (path.isEmpty())
        return;
    QString error;
    const QImage mask = readImage(path, size, &error);
    if (mask.isNull()) {
        QMessageBox::warning(this, tr("Cannot load stencil"), error);
        return;
    }
    if (!mask.hasAlphaChannel()) {
        QMessageBox::information(this, tr("Stencil needs transparency"),
            tr("Use an image with transparent areas, such as a transparent PNG or an SVG. Mask brightness is not used."));
        return;
    }
    m_document.editSelected(tr("Apply stencil mask"), [mask](Layer &layer) { layer.mask = mask; });
}

void MainWindow::exportPng()
{
    QString path = QFileDialog::getSaveFileName(this, tr("Export PNG"), {}, tr("PNG image (*.png)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(".png", Qt::CaseInsensitive))
        path += ".png";
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, tr("Export failed"), file.errorString());
        return;
    }
    QImageWriter writer(&file, "PNG");
    if (!writer.write(renderDocument(m_document.state()))) {
        QMessageBox::warning(this, tr("Export failed"), writer.errorString());
        return;
    }
    if (!file.commit()) {
        QMessageBox::warning(this, tr("Export failed"), file.errorString());
        return;
    }
    statusBar()->showMessage(tr("Exported %1").arg(path), 5000);
}

void MainWindow::showRecipe()
{
    QDialog dialog(this);
    dialog.setObjectName("paintingRecipeDialog");
    dialog.setWindowTitle(tr("Painting recipe"));
    dialog.resize(820, 640);
    auto *layout = new QVBoxLayout(&dialog);
    auto *form = new QFormLayout;
    auto *width = new QDoubleSpinBox(&dialog);
    width->setObjectName("recipeCanvasWidth");
    width->setRange(0, 1000000);
    width->setDecimals(1);
    width->setSuffix(tr(" mm"));
    width->setSpecialValueText(tr("Not set (pixels only)"));
    width->setKeyboardTracking(false);
    form->addRow(tr("Canvas physical width"), width);
    layout->addLayout(form);
    auto *preview = new QTextBrowser(&dialog);
    preview->setObjectName("recipePreview");
    preview->setOpenExternalLinks(false);
    preview->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    layout->addWidget(preview, 1);
    const auto refresh = [this, width, preview] {
        const QSignalBlocker blocker(width);
        width->setValue(m_document.state().physicalWidthMm);
        preview->setPlainText(buildRecipe(m_document.state()));
    };
    connect(&m_document, &Document::changed, &dialog, refresh);
    connect(width, qOverload<double>(&QDoubleSpinBox::valueChanged), &m_document, &Document::setPhysicalWidthMm);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    auto *copy = buttons->addButton(tr("Copy recipe"), QDialogButtonBox::ActionRole);
    copy->setObjectName("copyRecipeButton");
    auto *exportButton = buttons->addButton(tr("Export recipe…"), QDialogButtonBox::ActionRole);
    exportButton->setObjectName("exportRecipeButton");
    connect(copy, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(buildRecipe(m_document.state())); });
    connect(exportButton, &QPushButton::clicked, this, &MainWindow::exportRecipe);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    refresh();
    dialog.exec();
}

void MainWindow::exportRecipe()
{
    QString path = QFileDialog::getSaveFileName(this, tr("Export stencil recipe"),
        "stencil-recipe.md", tr("Markdown recipe (*.md)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(".md", Qt::CaseInsensitive))
        path += ".md";
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, tr("Cannot export recipe"), file.errorString());
        return;
    }
    const auto bytes = buildRecipe(m_document.state()).toUtf8();
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        QMessageBox::warning(this, tr("Cannot export recipe"), file.errorString());
        return;
    }
    statusBar()->showMessage(tr("Exported recipe to %1").arg(path), 5000);
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (confirmDiscard())
        event->accept();
    else
        event->ignore();
}

} // namespace artgui
