#include "history.h"
#include "document.h"
#include "gradientutils.h"
#include "renderer.h"

#include <QLineF>
#include <QSet>
#include <QtMath>
#include <algorithm>

namespace artgui {
namespace {

bool samePattern(const PatternSettings &a, const PatternSettings &b)
{
    return a.kind == b.kind && a.spacing == b.spacing && a.thickness == b.thickness &&
           a.angle == b.angle && a.offsetX == b.offsetX && a.offsetY == b.offsetY &&
           a.amplitude == b.amplitude && a.wavelength == b.wavelength && a.inverted == b.inverted && a.corners == b.corners;
}

bool sameCapture(const CapturedStencil &a, const CapturedStencil &b)
{
    return samePattern(a.pattern, b.pattern) && a.canvasSize == b.canvasSize &&
           a.layerToCanvas == b.layerToCanvas && a.sourceId == b.sourceId && a.name == b.name;
}

bool sameCaptures(const QVector<CapturedStencil> &a, const QVector<CapturedStencil> &b)
{
    if (a.size() != b.size())
        return false;
    for (int i = 0; i < a.size(); ++i)
        if (!sameCapture(a[i], b[i]))
            return false;
    return true;
}

template<typename T> const T *findId(const QVector<T> &items, const QUuid &id)
{
    const auto it = std::find_if(items.cbegin(), items.cend(), [&id](const T &item) { return item.id == id; });
    return it == items.cend() ? nullptr : &*it;
}

HistoryEntry paintEntry(HistoryKind kind, const QString &title, const Layer &layer, const QSize &canvas)
{
    HistoryEntry entry;
    entry.kind = kind;
    entry.title = title + QStringLiteral(" — ") + layer.name;
    entry.canvasSize = canvas;
    entry.hasPaint = true;
    entry.imageStencil = !layer.mask.isNull();
    entry.paint = layer;
    return entry;
}

QString number(double value) { return QString::number(qAbs(value) < 0.005 ? 0.0 : value, 'f', 2); }

QString distance(double pixels, double mmPerPixel)
{
    QString result = number(pixels) + " px";
    if (mmPerPixel > 0)
        result += " / " + number(pixels * mmPerPixel) + " mm";
    return result;
}

QString pointText(const QPointF &point, double mmPerPixel)
{
    return "X " + distance(point.x(), mmPerPixel) + ", Y " + distance(point.y(), mmPerPixel);
}

QString patternText(const PatternSettings &pattern, double mmPerPixel, const QSize &canvas = {})
{
    QStringList lines;
    const QString shape = pattern.kind == PatternKind::Rings ? "Rings" :
                          pattern.kind == PatternKind::Waves ? "Waves" : "Stripes";
    lines << "Pattern: " + shape
          << "Angle: " + number(pattern.angle) + " degrees clockwise from vertical (90 = horizontal)"
          << "Thickness: " + distance(pattern.thickness, mmPerPixel)
          << "Gap: " + distance(pattern.gap(), mmPerPixel)
          << "Offset from canvas center: " + pointText(QPointF(pattern.offsetX, pattern.offsetY), mmPerPixel)
          << QString("Swap painted/protected areas: %1").arg(pattern.inverted ? "yes" : "no");
    if (pattern.kind == PatternKind::Waves)
        lines << "Wave height: " + distance(pattern.amplitude, mmPerPixel)
              << "Wavelength: " + distance(pattern.wavelength, mmPerPixel);
    if (pattern.distorted() && !canvas.isEmpty()) {
        // Measurements above describe the flat sheet; the pin places it.
        const auto corners = cornerPositions(pattern, canvas.width(), canvas.height());
        const char *names[4] = {"top-left", "top-right", "bottom-right", "bottom-left"};
        lines << "Distorted layout: the tape keeps the thickness above; gaps follow the perspective. "
                 "Lay out the undistorted pattern and map its corners to, from canvas top-left:";
        for (int i = 0; i < 4; ++i)
            lines << QString("  %1: ").arg(names[i]) + pointText(QPointF(corners[i].x, corners[i].y), mmPerPixel);
    }
    if (pattern.kind == PatternKind::Stripes)
        lines << "Paint opening width: " + distance(pattern.inverted ? pattern.gap() : pattern.thickness, mmPerPixel)
              << "Protected / tape width: " + distance(pattern.inverted ? pattern.thickness : pattern.gap(), mmPerPixel);
    return lines.join('\n');
}

QString matrixText(const QTransform &m)
{
    const auto coefficient = [](double value) { return QString::number(value, 'f', 8); };
    return QString("[%1, %2, %3, %4, %5, %6]")
        .arg(coefficient(m.m11()), coefficient(m.m12()), coefficient(m.m21()), coefficient(m.m22()), coefficient(m.dx()), coefficient(m.dy()));
}

QString paintText(const Layer &layer, bool imageStencil, const QSize &canvas, double physicalWidthMm)
{
    const double units = physicalWidthMm > 0 ? physicalWidthMm / canvas.width() : 0;
    QStringList lines;
    const QString blend = layer.blend == BlendMode::Multiply ? "Multiply" :
                          layer.blend == BlendMode::Screen ? "Screen" :
                          layer.blend == BlendMode::Overlay ? "Overlay" : "Normal";
    lines << "Layer: " + layer.name
          << QString("Visible: %1").arg(layer.visible ? "yes" : "no")
          << "Opacity: " + number(layer.opacity * 100) + "%; blend: " + blend
          << "Scale: " + number(layer.scale * 100) + "%; rotation: " + number(layer.rotation) + " degrees";
    const QTransform transform = layerTransform(layer);
    if (layer.kind == LayerKind::Postprocess) {
        const auto &s = layer.postprocess;
        lines << "Digital postprocess: composite of all earlier visible layers"
              << QString("Sampling cell: %1 px").arg(s.cellSize);
        if (s.kind == PostprocessKind::Dither) {
            lines << QString("Dithering: %1; %2 levels; %3").arg(s.algorithm == DitherAlgorithm::Ordered ? "ordered 4 x 4" : "Floyd-Steinberg")
                .arg(s.levels).arg(s.monochrome ? "monochrome" : "RGB");
            if (s.monochrome) lines << "Dark: " + s.dark.name() + "; light: " + s.light.name();
        } else {
            const QStringList inkBlends{"Screen", "Multiply", "Add", "Normal", "Overlay", "Difference", "Darken", "Lighten"};
            lines << QString("Color dots: %1; %2; %3%; tone through %4").arg(s.separation == ColorSeparation::RGB ? "RGB" : "CMYK")
                .arg(s.shape == DotShape::Circle ? "circles" : "squares").arg(s.dotSize)
                .arg(s.tone == DotTone::Area ? "dot area" : "dot opacity")
                << QString("Ink blend: %1; paper: %2").arg(inkBlends[int(s.inkBlend)]).arg(s.paper.name());
            for (int i = 0; i < (s.separation == ColorSeparation::RGB ? 3 : 4); ++i)
                lines << QString("Channel %1: %2; offset %3, %4 px").arg(i + 1).arg(s.inks[i].name()).arg(s.offsets[i].x()).arg(s.offsets[i].y());
        }
        return lines.join('\n');
    } else if (layer.kind == LayerKind::Passepartout) {
        const auto &m = layer.passepartoutMargins;
        lines << "Passepartout color: " + layer.passepartoutColor.name(QColor::HexArgb)
              << "Left margin: " + distance(m.left() * layer.scale, units)
              << "Top margin: " + distance(m.top() * layer.scale, units)
              << "Right margin: " + distance(m.right() * layer.scale, units)
              << "Bottom margin: " + distance(m.bottom() * layer.scale, units)
              << "Opening width: " + distance((layer.size.width() - m.left() - m.right()) * layer.scale, units)
              << "Opening height: " + distance((layer.size.height() - m.top() - m.bottom()) * layer.scale, units);
    } else if (layer.kind == LayerKind::Gradient && layer.gradient == GradientKind::Solid) {
        lines << "Solid color fill: " + layer.colorStops.first().second.name(QColor::HexArgb);
    } else if (layer.kind == LayerKind::Gradient) {
        const auto start = transform.map(gradientPoint(layer, layer.gradientStart));
        const auto end = transform.map(gradientPoint(layer, layer.gradientEnd));
        lines << QString("Gradient: %1").arg(layer.gradient == GradientKind::Radial ? "radial" : "linear")
              << QString("%1 from top-left: ").arg(layer.gradient == GradientKind::Radial ? "Center" : "Start") + pointText(start, units);
        if (layer.gradient == GradientKind::Radial)
            lines << "Radius: " + distance(QLineF(start, end).length(), units);
        else
            lines << "End from top-left: " + pointText(end, units);
        lines << "Colors (sRGB hex including alpha):";
        for (const auto &stop : layer.colorStops)
            lines << "  " + number(stop.first * 100) + "%: " + stop.second.name(QColor::HexArgb);
    } else {
        lines << "Image reference: " + layer.name
              << "Source size: " + QString::number(layer.size.width()) + " x " + QString::number(layer.size.height()) + " px"
              << "Image origin from canvas top-left: " + pointText(transform.map(QPointF(0, 0)), units);
    }
    if (imageStencil)
        lines << "An image-alpha stencil is also applied; use the source stencil image as a reference.";
    if (layer.pattern.kind != PatternKind::None) {
        CapturedStencil legacy{layer.pattern, layer.size, QTransform{}};
        PatternSettings effective;
        lines << "Layer-local stencil:";
        if (effectiveStencil(legacy, layer, canvas, &effective))
            lines << patternText(effective, units);
    }
    if (layer.paintedStencils.isEmpty()) {
        lines << ((!imageStencil && layer.pattern.kind == PatternKind::None) ?
            "Captured stencils: none (unrestricted paint)." : "No captured stencil history; the layer/image stencil above still applies.");
    } else {
        lines << "Stencil protection for this paint pass (use these stencils together):";
        for (int i = 0; i < layer.paintedStencils.size(); ++i) {
            const auto &stencil = layer.paintedStencils[i];
            lines << QString("Stencil %1: %2").arg(i + 1).arg(stencil.name.isEmpty() ? "unnamed" : stencil.name);
            PatternSettings effective;
            if (effectiveStencil(stencil, layer, canvas, &effective)) {
                lines << patternText(effective, units, canvas);
            } else {
                lines << patternText(stencil.pattern, 0, stencil.canvasSize)
                      << QString("Reference stencil canvas: %1 x %2 px").arg(stencil.canvasSize.width()).arg(stencil.canvasSize.height())
                      << "Transform from reference stencil canvas to final canvas (m11, m12, m21, m22, dx, dy): " +
                          matrixText(stencil.layerToCanvas.inverted() * transform);
            }
        }
    }
    return lines.join('\n');
}

} // namespace

void recoverHistory(DocumentState &state)
{
    state.historyRecovered = true;
    for (const auto &layer : state.layers) {
        auto entry = paintEntry(HistoryKind::LayerAdded, "Recovered paint layer", layer, state.canvasSize);
        entry.recovered = true;
        entry.fixedStencils = layer.paintedStencils;
        entry.useActiveStencils = false;
        entry.captureTransform = layerTransform(layer);
        state.history.append(entry);
    }
    for (const auto &mask : state.masks) {
        HistoryEntry entry;
        entry.kind = HistoryKind::StencilPlaced;
        entry.title = "Recovered active stencil — " + mask.name;
        entry.canvasSize = state.canvasSize;
        entry.stencils = {mask};
        entry.recovered = true;
        state.history.append(entry);
    }
}

bool sameCapturedStencils(const QVector<CapturedStencil> &a, const QVector<CapturedStencil> &b)
{
    return sameCaptures(a, b);
}

QString processStepTitle(const HistoryEntry &entry)
{
    if (entry.hasPaint) {
        const auto &paint = entry.paint;
        const QString action = paint.kind == LayerKind::Postprocess ?
            (paint.postprocess.kind == PostprocessKind::Dither ? "Dithering" : "Color dots") :
            paint.kind == LayerKind::Passepartout ? "Passepartout" : paint.kind == LayerKind::Image ? "Image" :
            paint.gradient == GradientKind::Solid ? "Color fill" :
            paint.gradient == GradientKind::Radial ? "Radial gradient" : "Linear gradient";
        return action + " — " + paint.name;
    }
    const QString name = entry.stencils.isEmpty() ? "Stencil" : entry.stencils.first().name;
    return (entry.kind == HistoryKind::StencilLifted ? "Lift stencil — " :
            entry.kind == HistoryKind::StencilEdited ? "Change stencil — " : "Place stencil — ") + name;
}

bool replayHistory(DocumentState &state, QString *error)
{
    QVector<Layer> layers;
    QVector<CompositionMask> masks;
    QSet<QUuid> paintIds, stencilIds, stepIds;
    const auto reject = [error](const QString &message) { if (error) *error = message; return false; };
    if (state.history.size() > 100000)
        return reject("The process exceeds the 100,000 step limit.");
    for (auto &entry : state.history) {
        if (entry.id.isNull() || stepIds.contains(entry.id))
            return reject("Every step must have a unique identifier.");
        stepIds.insert(entry.id);
        if (entry.kind == HistoryKind::LayerAdded) {
            if (!entry.hasPaint || entry.paint.id.isNull() || paintIds.contains(entry.paint.id) ||
                stencilIds.contains(entry.paint.id) || layers.size() >= 256)
                return reject("Invalid or duplicate paint step (maximum 256 paint steps).");
            Layer layer = entry.paint;
            if (int(layer.kind) < 0 || int(layer.kind) > int(LayerKind::Postprocess) ||
                !validGradient(layer) || !validPattern(layer.pattern) || !validPassepartout(layer) ||
                (layer.kind == LayerKind::Image && layer.image.isNull()) ||
                !entry.captureTransform.isInvertible())
                return reject("A paint step has invalid source data or placement.");
            layer.paintedStencils = entry.fixedStencils;
            if (entry.useActiveStencils) {
                for (const auto &mask : masks)
                    if (mask.enabled)
                        layer.paintedStencils.append({mask.pattern, entry.canvasSize, entry.captureTransform, mask.id, mask.name});
            }
            if (layer.paintedStencils.size() > 128)
                return reject("A paint step exceeds the 128 captured stencil limit.");
            if (layer.kind == LayerKind::Postprocess && (!validPostprocess(layer.postprocess) ||
                layer.size != state.canvasSize || !layer.position.isNull() || layer.scale != 1.0 || layer.rotation != 0.0 ||
                !layer.image.isNull() || !layer.mask.isNull() || layer.pattern.kind != PatternKind::None ||
                !layer.paintedStencils.isEmpty() || entry.useActiveStencils))
                return reject("A postprocess has invalid settings, bounds or masks.");
            entry.paint = layer;
            entry.imageStencil = !layer.mask.isNull();
            paintIds.insert(layer.id);
            layers.append(layer);
        } else {
            if (entry.hasPaint || entry.stencils.size() != 1 ||
                (entry.kind != HistoryKind::StencilPlaced && entry.kind != HistoryKind::StencilEdited &&
                 entry.kind != HistoryKind::StencilLifted))
                return reject("Unsupported process step.");
            const auto stencil = entry.stencils.first();
            if (stencil.id.isNull() || paintIds.contains(stencil.id) ||
                !validPattern(stencil.pattern) || stencil.pattern.kind == PatternKind::None)
                return reject("Invalid stencil step.");
            auto it = std::find_if(masks.begin(), masks.end(), [&stencil](const CompositionMask &mask) { return mask.id == stencil.id; });
            if (entry.kind == HistoryKind::StencilPlaced) {
                if (stencilIds.contains(stencil.id) || masks.size() >= 64)
                    return reject("A stencil can be placed once, with at most 64 stencils down at a time.");
                stencilIds.insert(stencil.id);
                masks.append(stencil);
            } else {
                if (it == masks.end())
                    return reject("Place a stencil before changing or lifting it. Its lift must follow its placement.");
                if (entry.kind == HistoryKind::StencilLifted) {
                    entry.stencils = {*it};
                    masks.erase(it);
                } else {
                    *it = stencil;
                }
            }
        }
        entry.title = processStepTitle(entry);
    }
    state.layers = layers;
    state.masks = masks;
    if (!paintIds.contains(state.selectedId))
        state.selectedId = layers.isEmpty() ? QUuid{} : layers.last().id;
    if (!stencilIds.contains(state.selectedMaskId))
        state.selectedMaskId = masks.isEmpty() ? QUuid{} : masks.last().id;
    if (!stepIds.contains(state.selectedStepId))
        state.selectedStepId = state.history.isEmpty() ? QUuid{} : state.history.last().id;
    if (const auto *step = findId(state.history, state.selectedStepId)) {
        if (step->hasPaint) state.selectedId = step->paint.id;
        else if (step->kind != HistoryKind::StencilLifted) state.selectedMaskId = step->stencils.first().id;
    }
    return true;
}

void prepareEditableHistory(DocumentState &state)
{
    if (state.editableHistory) {
        if (state.history.isEmpty() && (!state.layers.isEmpty() || !state.masks.isEmpty()))
            recoverHistory(state);
        return;
    }
    // Version 6 logged edits as snapshots. Keep stencil operations, fold paint
    // edits into their paint pass, and recover image sources from the live layer.
    QVector<HistoryEntry> sequence;
    QVector<CompositionMask> active;
    QSet<QUuid> seen;
    for (auto entry : state.history) {
        if (entry.kind == HistoryKind::LayerAdded && entry.hasPaint) {
            const auto *final = findId(state.layers, entry.paint.id);
            if (!final || seen.contains(final->id))
                continue;
            seen.insert(final->id);
            entry.captureTransform = layerTransform(entry.paint);
            if (!entry.paint.paintedStencils.isEmpty())
                entry.captureTransform = entry.paint.paintedStencils.first().layerToCanvas;
            entry.paint = *final;
            QVector<CapturedStencil> expected;
            for (const auto &mask : active)
                if (mask.enabled)
                    expected.append({mask.pattern, entry.canvasSize, entry.captureTransform, mask.id, mask.name});
            const int offset = int(final->paintedStencils.size()) - int(expected.size());
            bool match = !entry.recovered && offset >= 0;
            for (int i = 0; match && i < expected.size(); ++i)
                match = sameCapture(expected[i], final->paintedStencils[offset + i]);
            entry.useActiveStencils = match;
            entry.fixedStencils = match ? final->paintedStencils.mid(0, offset) : final->paintedStencils;
            sequence.append(entry);
        } else if (entry.kind == HistoryKind::StencilPlaced || entry.kind == HistoryKind::StencilEdited ||
                   entry.kind == HistoryKind::StencilLifted) {
            for (const auto &mask : entry.stencils) {
                auto it = std::find_if(active.begin(), active.end(), [&mask](const CompositionMask &m) { return m.id == mask.id; });
                if (entry.kind == HistoryKind::StencilPlaced)
                    active.append(mask);
                else if (it != active.end()) {
                    if (entry.kind == HistoryKind::StencilLifted) active.erase(it);
                    else *it = mask;
                }
            }
            sequence.append(entry);
        }
    }
    for (const auto &layer : state.layers) {
        if (seen.contains(layer.id)) continue;
        auto entry = paintEntry(HistoryKind::LayerAdded, "Recovered paint", layer, state.canvasSize);
        entry.recovered = true;
        entry.useActiveStencils = false;
        entry.fixedStencils = layer.paintedStencils;
        entry.captureTransform = layerTransform(layer);
        sequence.prepend(entry);
    }
    QSet<QUuid> placed;
    for (const auto &entry : sequence)
        if (entry.kind == HistoryKind::StencilPlaced && !entry.stencils.isEmpty())
            placed.insert(entry.stencils.first().id);
    for (const auto &mask : state.masks) {
        if (placed.contains(mask.id)) continue;
        HistoryEntry entry;
        entry.kind = HistoryKind::StencilPlaced;
        entry.canvasSize = state.canvasSize;
        entry.stencils = {mask};
        entry.recovered = true;
        sequence.append(entry);
        state.historyRecovered = true;
    }
    // Preserve a manually reordered legacy paint stack and its existing clips.
    QVector<HistoryEntry> paint;
    for (const auto &layer : state.layers)
        for (const auto &entry : sequence)
            if (entry.hasPaint && entry.paint.id == layer.id) { paint.append(entry); break; }
    int index = 0;
    for (auto &entry : sequence) {
        if (!entry.hasPaint) continue;
        if (entry.paint.id != paint[index].paint.id) {
            entry = paint[index];
            entry.fixedStencils = entry.paint.paintedStencils;
            entry.useActiveStencils = false;
        }
        ++index;
    }
    state.history = sequence;
    state.editableHistory = true;
}

bool effectiveStencil(const CapturedStencil &stencil, const Layer &layer,
                      const QSize &canvas, PatternSettings *pattern)
{
    const QTransform transform = stencil.layerToCanvas.inverted() * layerTransform(layer);
    // A corner pin can only be described directly when paint did not move
    // since capture; otherwise the recipe falls back to its capture canvas.
    if (stencil.pattern.distorted()) {
        if (!qFuzzyIsNull(transform.m11() - 1) || !qFuzzyIsNull(transform.m22() - 1) ||
            !qFuzzyIsNull(transform.m12()) || !qFuzzyIsNull(transform.m21()) ||
            qAbs(transform.dx()) > 1e-6 || qAbs(transform.dy()) > 1e-6 || stencil.canvasSize != canvas)
            return false;
        *pattern = stencil.pattern;
        return true;
    }
    const double sx = std::hypot(transform.m11(), transform.m12());
    const double sy = std::hypot(transform.m21(), transform.m22());
    const double dot = transform.m11() * transform.m21() + transform.m12() * transform.m22();
    if (sx <= 0 || qAbs(sx - sy) > 1e-8 * qMax(sx, sy) || qAbs(dot) > 1e-8 * sx * sy || transform.determinant() <= 0)
        return false;
    *pattern = stencil.pattern;
    const auto center = transform.map(QPointF(stencil.canvasSize.width() / 2.0 + pattern->offsetX,
                                               stencil.canvasSize.height() / 2.0 + pattern->offsetY));
    pattern->offsetX = center.x() - canvas.width() / 2.0;
    pattern->offsetY = center.y() - canvas.height() / 2.0;
    pattern->angle = std::remainder(pattern->angle + qRadiansToDegrees(std::atan2(transform.m12(), transform.m11())), 360.0);
    pattern->spacing *= sx;
    pattern->thickness *= sx;
    pattern->amplitude *= sx;
    pattern->wavelength *= sx;
    return true;
}

QString historyEntryText(const HistoryEntry &entry, double physicalWidthMm)
{
    QStringList lines;
    lines << entry.title;
    if (entry.kind == HistoryKind::StencilPlaced)
        lines << "Protection begins here and continues until this stencil's lift step.";
    if (entry.kind == HistoryKind::StencilLifted)
        lines << "Lift this stencil here. Later paint passes no longer use it; earlier paint remains protected.";
    if (entry.recovered)
        lines << "Recovered from saved data; the original operation sequence is unavailable.";
    const double units = physicalWidthMm > 0 ? physicalWidthMm / entry.canvasSize.width() : 0;
    for (const auto &mask : entry.stencils)
        lines << "Stencil: " + mask.name + QString(mask.enabled ? " (enabled)" : " (disabled)")
              << patternText(mask.pattern, units, entry.canvasSize);
    if (entry.hasPaint)
        lines << paintText(entry.paint, entry.imageStencil, entry.canvasSize, physicalWidthMm);
    if (!entry.layerOrder.isEmpty())
        lines << "Layer order, bottom to top: " + entry.layerOrder.join(" → ");
    return lines.join("\n\n");
}

QString buildRecipe(const DocumentState &state)
{
    QStringList lines;
    lines << "# ArtGui stencil recipe" << "## Canvas"
          << QString("Resolution: %1 x %2 px.").arg(state.canvasSize.width()).arg(state.canvasSize.height());
    if (state.physicalWidthMm > 0)
        lines << "Physical size: " + number(state.physicalWidthMm) + " x " +
            number(state.physicalWidthMm * state.canvasSize.height() / state.canvasSize.width()) + " mm.";
    else
        lines << "Physical width is not set; measurements are in pixels. Set canvas width in the history panel for millimeters.";
    lines << "Stencil offsets use the canvas center as origin; +X is right and +Y is down. Gradient positions use the top-left."
          << "## Painting sequence"
          << "Follow these steps from top to bottom. Keep each stencil down until its lift step. Paint uses every enabled stencil currently down. Hidden paint passes can be skipped.";
    if (state.historyRecovered)
        lines << "Earlier history was reconstructed from saved layers and stencils. The original placement/lift sequence was not recorded. Recovered paint can retain saved stencil shapes independently of the sequence.";
    for (int i = 0; i < state.history.size(); ++i)
        lines << QString("### Step %1").arg(i + 1) << historyEntryText(state.history[i], state.physicalWidthMm);
    lines << "## Final paint reference (bottom to top)"
          << "These are the resulting paint shapes and colors after replaying the sequence, including retained image and legacy clips.";
    for (int i = 0; i < state.layers.size(); ++i)
        lines << QString("### Paint pass %1").arg(i + 1)
              << paintText(state.layers[i], !state.layers[i].mask.isNull(), state.canvasSize, state.physicalWidthMm);
    return lines.join("\n\n") + '\n';
}

int layerCreationStep(const DocumentState &state, const QUuid &id)
{
    for (int i = 0; i < state.history.size(); ++i) {
        const auto &entry = state.history[i];
        if (entry.kind == HistoryKind::LayerAdded && entry.hasPaint && entry.paint.id == id)
            return i + 1;
    }
    return 0;
}

int stencilPlacementStep(const DocumentState &state, const QUuid &id)
{
    for (int i = 0; i < state.history.size(); ++i) {
        const auto &entry = state.history[i];
        if (entry.kind != HistoryKind::StencilPlaced)
            continue;
        for (const auto &mask : entry.stencils)
            if (mask.id == id)
                return i + 1;
    }
    return 0;
}

int stencilCaptureStep(const DocumentState &state, const Layer &layer, int captureIndex)
{
    if (captureIndex < 0 || captureIndex >= layer.paintedStencils.size())
        return 0;
    int applied = 0;
    for (int i = int(state.history.size()) - 1; i >= 0; --i) {
        const auto &entry = state.history[i];
        if (!entry.hasPaint || entry.paint.id != layer.id)
            continue;
        if (captureIndex >= entry.paint.paintedStencils.size() ||
            !sameCapture(entry.paint.paintedStencils[captureIndex], layer.paintedStencils[captureIndex]))
            break;
        if (!entry.useActiveStencils || captureIndex < entry.fixedStencils.size())
            return 0;
        applied = i + 1;
    }
    return applied;
}

QString historyStepLabel(int step)
{
    return step > 0 ? QString("Step %1").arg(step) : QStringLiteral("Earlier");
}

QString layerStencilSummary(const DocumentState &state, const Layer &layer, bool includeSettings)
{
    QStringList lines;
    if (!layer.mask.isNull())
        lines << "Image-alpha stencil retained.";
    if (layer.pattern.kind != PatternKind::None)
        lines << "Saved layer stencil retained.";
    for (int i = 0; i < layer.paintedStencils.size(); ++i) {
        const auto &capture = layer.paintedStencils[i];
        const auto *source = capture.sourceId.isNull() ? nullptr : findId(state.masks, capture.sourceId);
        const QString name = !capture.name.isEmpty() ? capture.name : source ? source->name : "Saved stencil";
        const QString guide = capture.sourceId.isNull() ? "source history unavailable" :
            !source ? "guide lifted" : source->enabled ? "guide still placed" : "guide disabled";
        const int step = stencilCaptureStep(state, layer, i);
        lines << (step > 0 ? QString("%1 — placed %2; used %3; %4.")
            .arg(name, historyStepLabel(stencilPlacementStep(state, capture.sourceId)), historyStepLabel(step), guide) :
            QString("%1 — retained stencil shape; %2.").arg(name, guide));
        if (includeSettings)
            lines << QString("Captured settings: %1°, thickness %2 px, gap %3 px. This painted shape stays when lifted.")
                .arg(number(capture.pattern.angle), number(capture.pattern.thickness), number(capture.pattern.gap()));
    }
    if (lines.isEmpty())
        return "No stencil protects this paint step at its current position in the sequence.";
    return lines.join('\n');
}

QString stencilUseSummary(const DocumentState &state, const CompositionMask &stencil)
{
    QStringList uses;
    for (const auto &layer : state.layers) {
        const bool used = std::any_of(layer.paintedStencils.cbegin(), layer.paintedStencils.cend(),
            [&stencil](const CapturedStencil &capture) { return capture.sourceId == stencil.id; });
        if (used)
            uses << layer.name + " (" + historyStepLabel(layerCreationStep(state, layer.id)) + ")";
    }
    const bool placed = findId(state.masks, stencil.id) != nullptr;
    return QString("Placed: %1. %2\n%3\nLift removes only the guide. All paint layers remain.")
        .arg(historyStepLabel(stencilPlacementStep(state, stencil.id)),
             !placed ? "Lifted; new paint no longer uses it." : stencil.enabled ? "Active for new paint." : "Disabled for new paint.",
             uses.isEmpty() ? "Recorded uses: none yet." : "Painted through this stencil: " + uses.join(", "));
}

QString nextGradientSummary(const DocumentState &state)
{
    QStringList active;
    for (const auto &mask : state.masks)
        if (mask.enabled)
            active << mask.name + " (" + historyStepLabel(stencilPlacementStep(state, mask.id)) + ")";
    QString text = active.isEmpty() ? "Next gradient: no active stencils." :
                                   "Next gradient uses: " + active.join(", ") + ".";
    const auto *selected = findId(state.layers, state.selectedId);
    if (selected && selected->kind == LayerKind::Image &&
        (!selected->mask.isNull() || selected->pattern.kind != PatternKind::None || !selected->paintedStencils.isEmpty()))
        text += " The selected image's existing stencil shape is also kept.";
    return text;
}

} // namespace artgui
