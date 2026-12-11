#pragma once

#include "document.h"
#include <QWidget>

class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QPushButton;

namespace artgui {

class PassepartoutEditor : public QWidget {
    Q_OBJECT
public:
    explicit PassepartoutEditor(Document *document, QWidget *parent = nullptr);

private:
    void refresh();
    void chooseColor();
    qreal unitsPerPixel() const;
    Document *m_document;
    QComboBox *m_units;
    QDoubleSpinBox *m_left, *m_top, *m_right, *m_bottom, *m_physicalWidth;
    QPushButton *m_color;
    QLabel *m_opening;
    QFormLayout *m_form;
    bool m_refreshing = false;
};

} // namespace artgui
