#pragma once

#include "document.h"
#include <QWidget>

class QListWidget;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QComboBox;
class QCheckBox;
class QGroupBox;
class QPushButton;
class QStackedWidget;

namespace artgui {

class HistoryPanel : public QWidget {
    Q_OBJECT
public:
    explicit HistoryPanel(Document *document, QWidget *parent = nullptr);
    QWidget *paintEditor() const { return m_paintEditor; }

signals:
    void overlayVisibilityChanged(bool visible);

private:
    void refresh();
    void refreshDetails();
    void syncSelection();
    Document *m_document;
    QListWidget *m_list;
    QStackedWidget *m_editorStack;
    QLabel *m_notice;
    QLabel *m_editHint;
    QLabel *m_stencilUsage;
    QLabel *m_nextGradient;
    QWidget *m_paintEditor;
    QLineEdit *m_name;
    QGroupBox *m_stencilEditor;
    QComboBox *m_pattern;
    QDoubleSpinBox *m_angle, *m_thickness, *m_gap, *m_offsetX, *m_offsetY, *m_amplitude, *m_wavelength;
    QCheckBox *m_inverted, *m_enabled, *m_overlay;
    QPushButton *m_up, *m_down, *m_duplicate, *m_delete, *m_lift, *m_apply, *m_resetDistortion;
    bool m_refreshing = false;
    QString m_error;
    QUuid m_selectedEntry;
};

} // namespace artgui
