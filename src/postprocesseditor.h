#pragma once

#include "document.h"
#include <QWidget>

class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
class QFormLayout;
class QGroupBox;
class QLabel;
class QPushButton;

namespace artgui {

class PostprocessEditor : public QWidget {
    Q_OBJECT
public:
    explicit PostprocessEditor(Document *document, QWidget *parent = nullptr);

private:
    void refresh();
    void chooseColor(int channel);
    void edit(const QString &description, const std::function<void(PostprocessSettings &)> &setter);
    Document *m_document;
    QComboBox *m_kind, *m_algorithm, *m_palette, *m_separation, *m_shape, *m_tone, *m_blend;
    QSpinBox *m_cell, *m_levels;
    QDoubleSpinBox *m_size;
    QGroupBox *m_dither, *m_dots;
    QFormLayout *m_ditherForm;
    QPushButton *m_dark, *m_light, *m_paper;
    std::array<QPushButton *, 4> m_inks;
    std::array<QDoubleSpinBox *, 4> m_offsetX, m_offsetY;
    std::array<QLabel *, 4> m_channels;
    bool m_refreshing = false;
};

} // namespace artgui
