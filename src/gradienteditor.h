#pragma once

#include "document.h"

#include <QWidget>

class QComboBox;
class QDoubleSpinBox;
class QListWidget;
class QPushButton;
class QSpinBox;
class QFormLayout;
class QLabel;

namespace artgui {

class GradientRamp;

class GradientEditor : public QWidget {
    Q_OBJECT
public:
    explicit GradientEditor(Document *document, QWidget *parent = nullptr);

signals:
    void placementRequested();

private:
    void refresh();
    void refreshStop();
    void addColor();
    void removeColor();
    void chooseColor();

    Document *m_document;
    QComboBox *m_kind;
    QSpinBox *m_count;
    GradientRamp *m_ramp;
    QListWidget *m_stops;
    QPushButton *m_color;
    QDoubleSpinBox *m_position;
    QPushButton *m_add;
    QPushButton *m_remove;
    QPushButton *m_place, *m_reset;
    QLabel *m_hint, *m_colorsHint;
    QFormLayout *m_typeForm, *m_stopForm;
    QUuid m_layerId;
    int m_stopIndex = 0;
    bool m_refreshing = false;
};

} // namespace artgui
