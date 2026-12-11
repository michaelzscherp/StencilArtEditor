#pragma once

#include <QColor>
#include <QImage>
#include <QPointF>
#include <array>

namespace artgui {

enum class PostprocessKind { Dither, ColorDots };
enum class DitherAlgorithm { Ordered, FloydSteinberg };
enum class ColorSeparation { RGB, CMYK };
enum class DotShape { Circle, Square };
enum class DotTone { Area, Opacity };
enum class InkBlend { Screen, Multiply, Add, Normal, Overlay, Difference, Darken, Lighten };

struct PostprocessSettings {
    PostprocessKind kind = PostprocessKind::Dither;
    int cellSize = 1;
    DitherAlgorithm algorithm = DitherAlgorithm::Ordered;
    int levels = 2;
    bool monochrome = false;
    QColor dark = Qt::black;
    QColor light = Qt::white;
    ColorSeparation separation = ColorSeparation::RGB;
    DotShape shape = DotShape::Circle;
    DotTone tone = DotTone::Area;
    qreal dotSize = 110.0;
    InkBlend inkBlend = InkBlend::Screen;
    QColor paper = Qt::black;
    std::array<QColor, 4> inks{{Qt::red, Qt::green, Qt::blue, Qt::black}};
    std::array<QPointF, 4> offsets{{{-0.7, 0}, {0, 0}, {0.7, 0.4}, {0, 0}}};
};

bool validPostprocess(const PostprocessSettings &settings);
void setColorSeparation(PostprocessSettings &settings, ColorSeparation separation);
QImage renderPostprocess(const QImage &source, const PostprocessSettings &settings);

} // namespace artgui
