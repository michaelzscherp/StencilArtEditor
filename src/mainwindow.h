#pragma once

#include "document.h"

#include <QMainWindow>

class QComboBox;
class QCheckBox;
class QDoubleSpinBox;
class QGroupBox;
class QLabel;
class QPushButton;
class QAction;
class QMenu;

namespace artgui {

class CanvasView;
class GradientEditor;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void buildActions();
    void buildPanels();
    void refreshProperties();
    void refreshTitle();
    void newProject();
    void resizeProject();
    void openProject();
    bool save(bool choosePath = false);
    bool confirmDiscard();
    void importImages(const QStringList &paths);
    void importImageDialog();
    void applyMask();
    void exportPng();
    void showRecipe();
    void exportRecipe();

    Document m_document;
    CanvasView *m_canvas;
    QString m_path;
    QGroupBox *m_properties = nullptr;
    QGroupBox *m_gradientProperties = nullptr;
    QGroupBox *m_passepartoutProperties = nullptr;
    QGroupBox *m_postprocessProperties = nullptr;
    QGroupBox *m_patternProperties = nullptr;
    QDoubleSpinBox *m_opacity = nullptr;
    QDoubleSpinBox *m_x = nullptr;
    QDoubleSpinBox *m_y = nullptr;
    QDoubleSpinBox *m_scale = nullptr;
    QDoubleSpinBox *m_rotation = nullptr;
    QComboBox *m_blend = nullptr;
    GradientEditor *m_gradientEditor = nullptr;
    QAction *m_gradientToolAction = nullptr;
    QAction *m_distortToolAction = nullptr;
    QMenu *m_viewMenu = nullptr;
    QLabel *m_maskLabel = nullptr;
    QLabel *m_layerPlacement = nullptr;
    QComboBox *m_patternKind = nullptr;
    QDoubleSpinBox *m_patternSpacing = nullptr;
    QDoubleSpinBox *m_patternThickness = nullptr;
    QDoubleSpinBox *m_patternAngle = nullptr;
    QDoubleSpinBox *m_patternOffsetX = nullptr;
    QDoubleSpinBox *m_patternOffsetY = nullptr;
    QDoubleSpinBox *m_waveAmplitude = nullptr;
    QDoubleSpinBox *m_waveLength = nullptr;
    QCheckBox *m_patternInverted = nullptr;
    bool m_refreshing = false;
};

} // namespace artgui
