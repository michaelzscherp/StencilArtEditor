#pragma once

#include <QIcon>

namespace artgui {

enum class ToolIcon {
    Import, Export, Undo, Redo, LinearGradient, RadialGradient, ColorFill,
    Passepartout, GradientPlacement, Stencil, History, FitCanvas, Dither, ColorDots,
    DistortStencil
};

QIcon toolIcon(ToolIcon icon);

} // namespace artgui
