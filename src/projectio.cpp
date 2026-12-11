#include "projectio.h"
#include "gradientutils.h"

#include <QBuffer>
#include <QFile>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSet>
#include <cmath>
#include <utility>

namespace artgui {
namespace {

QString encodeImage(const QImage &image)
{
    if (image.isNull())
        return {};
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return QString::fromLatin1(bytes.toBase64());
}

QImage decodeImage(const QString &encoded)
{
    if (encoded.isEmpty())
        return {};
    QByteArray bytes = QByteArray::fromBase64(encoded.toLatin1());
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "PNG");
    if (!validImageSize(reader.size()))
        return {};
    return reader.read().convertToFormat(QImage::Format_ARGB32_Premultiplied);
}

bool fail(QString *error, const QString &message)
{
    if (error)
        *error = message;
    return false;
}

bool finiteNumber(const QJsonObject &object, const char *key, double minimum, double maximum)
{
    const auto value = object.value(QLatin1String(key));
    return value.isDouble() && std::isfinite(value.toDouble()) &&
           value.toDouble() >= minimum && value.toDouble() <= maximum;
}

bool integer(const QJsonObject &object, const char *key, int minimum, int maximum)
{
    if (!finiteNumber(object, key, minimum, maximum))
        return false;
    const double number = object.value(QLatin1String(key)).toDouble();
    return std::floor(number) == number;
}

QJsonObject encodePostprocess(const Layer &layer)
{
    if (layer.kind != LayerKind::Postprocess) return {};
    const auto &s = layer.postprocess;
    QJsonArray channels;
    for (int i = 0; i < 4; ++i)
        channels.append(QJsonObject{{"color", s.inks[i].name()}, {"x", s.offsets[i].x()}, {"y", s.offsets[i].y()}});
    return {{"kind", int(s.kind)}, {"cellSize", s.cellSize}, {"algorithm", int(s.algorithm)},
        {"levels", s.levels}, {"monochrome", s.monochrome}, {"dark", s.dark.name()}, {"light", s.light.name()},
        {"separation", int(s.separation)}, {"shape", int(s.shape)}, {"tone", int(s.tone)},
        {"dotSize", s.dotSize}, {"inkBlend", int(s.inkBlend)}, {"paper", s.paper.name()}, {"channels", channels}};
}

bool decodePostprocess(const QJsonObject &object, Layer *layer)
{
    if (layer->kind != LayerKind::Postprocess) return true;
    if (!integer(object, "kind", 0, 1) || !integer(object, "cellSize", 1, 128) ||
        !integer(object, "algorithm", 0, 1) || !integer(object, "levels", 2, 16) ||
        !object.value("monochrome").isBool() || !integer(object, "separation", 0, 1) ||
        !integer(object, "shape", 0, 1) || !integer(object, "tone", 0, 1) ||
        !finiteNumber(object, "dotSize", 10, 200) || !integer(object, "inkBlend", 0, 7) ||
        !object.value("channels").isArray() || object.value("channels").toArray().size() != 4) return false;
    auto &s = layer->postprocess;
    s.kind = PostprocessKind(object.value("kind").toInt());
    s.cellSize = object.value("cellSize").toInt();
    s.algorithm = DitherAlgorithm(object.value("algorithm").toInt());
    s.levels = object.value("levels").toInt();
    s.monochrome = object.value("monochrome").toBool();
    s.dark = QColor(object.value("dark").toString());
    s.light = QColor(object.value("light").toString());
    s.separation = ColorSeparation(object.value("separation").toInt());
    s.shape = DotShape(object.value("shape").toInt());
    s.tone = DotTone(object.value("tone").toInt());
    s.dotSize = object.value("dotSize").toDouble();
    s.inkBlend = InkBlend(object.value("inkBlend").toInt());
    s.paper = QColor(object.value("paper").toString());
    const auto channels = object.value("channels").toArray();
    for (int i = 0; i < 4; ++i) {
        const auto channel = channels[i].toObject();
        if (!finiteNumber(channel, "x", -1024, 1024) || !finiteNumber(channel, "y", -1024, 1024)) return false;
        s.inks[i] = QColor(channel.value("color").toString());
        s.offsets[i] = {channel.value("x").toDouble(), channel.value("y").toDouble()};
    }
    return validPostprocess(s);
}

QJsonObject encodePassepartout(const Layer &layer)
{
    const auto &m = layer.passepartoutMargins;
    return {{"left", m.left()}, {"top", m.top()}, {"right", m.right()}, {"bottom", m.bottom()},
            {"color", layer.passepartoutColor.name(QColor::HexArgb)}};
}

bool decodePassepartout(const QJsonObject &object, Layer *layer)
{
    if (layer->kind != LayerKind::Passepartout) return true;
    for (const auto *key : {"left", "top", "right", "bottom"})
        if (!finiteNumber(object, key, 0, 16384)) return false;
    layer->passepartoutMargins = {object.value("left").toDouble(), object.value("top").toDouble(),
                                  object.value("right").toDouble(), object.value("bottom").toDouble()};
    layer->passepartoutColor = QColor(object.value("color").toString());
    return validPassepartout(*layer);
}

QJsonObject encodePattern(const PatternSettings &pattern, bool useGap)
{
    QJsonObject object{
        {"kind", int(pattern.kind)}, {"thickness", pattern.thickness},
        {"angle", pattern.angle}, {"offsetX", pattern.offsetX},
        {"offsetY", pattern.offsetY}, {"amplitude", pattern.amplitude},
        {"wavelength", pattern.wavelength}, {"inverted", pattern.inverted}
    };
    if (useGap)
        object["gap"] = pattern.gap();
    else
        object["spacing"] = pattern.spacing;
    // Version 10: corner pin displacements, written only for distorted stencils.
    if (pattern.distorted()) {
        QJsonArray corners;
        for (const double value : pattern.corners)
            corners.append(value);
        object["corners"] = corners;
    }
    return object;
}

bool decodePattern(const QJsonObject &object, PatternSettings *pattern, bool useGap)
{
    if (!integer(object, "kind", useGap ? 1 : 0, 3) ||
        !finiteNumber(object, "thickness", 0.5, 4096) ||
        !finiteNumber(object, "angle", -360, 360) ||
        !finiteNumber(object, "offsetX", -1000000, 1000000) ||
        !finiteNumber(object, "offsetY", -1000000, 1000000) ||
        !finiteNumber(object, "amplitude", 0, 2048) ||
        !finiteNumber(object, "wavelength", 2, 4096) ||
        !object.value("inverted").isBool())
        return false;
    if (useGap ? !finiteNumber(object, "gap", 0, 4096) :
                 !finiteNumber(object, "spacing", 0.5, 8192))
        return false;
    pattern->kind = PatternKind(object.value("kind").toInt());
    pattern->thickness = object.value("thickness").toDouble();
    pattern->spacing = useGap ? pattern->thickness + object.value("gap").toDouble() :
                               object.value("spacing").toDouble();
    pattern->angle = object.value("angle").toDouble();
    pattern->offsetX = object.value("offsetX").toDouble();
    pattern->offsetY = object.value("offsetY").toDouble();
    pattern->amplitude = object.value("amplitude").toDouble();
    pattern->wavelength = object.value("wavelength").toDouble();
    pattern->inverted = object.value("inverted").toBool();
    pattern->corners = {};
    if (object.contains("corners")) {
        const auto corners = object.value("corners").toArray();
        if (!object.value("corners").isArray() || corners.size() != int(pattern->corners.size()))
            return false;
        for (int i = 0; i < corners.size(); ++i) {
            if (!corners[i].isDouble())
                return false;
            pattern->corners[i] = corners[i].toDouble();
        }
    }
    return validPattern(*pattern);
}

bool validCapturedStencil(const CapturedStencil &stencil)
{
    if (!validPattern(stencil.pattern) || stencil.pattern.kind == PatternKind::None ||
        !validImageSize(stencil.canvasSize) || !stencil.layerToCanvas.isAffine() ||
        !stencil.layerToCanvas.isInvertible())
        return false;
    for (const double number : {stencil.layerToCanvas.m11(), stencil.layerToCanvas.m12(),
                                stencil.layerToCanvas.m21(), stencil.layerToCanvas.m22(),
                                stencil.layerToCanvas.dx(), stencil.layerToCanvas.dy()})
        if (!std::isfinite(number) || std::abs(number) > 1e9)
            return false;
    return true;
}

QJsonObject encodeCapture(const CapturedStencil &stencil)
{
    const auto &m = stencil.layerToCanvas;
    return {{"pattern", encodePattern(stencil.pattern, true)},
        {"width", stencil.canvasSize.width()}, {"height", stencil.canvasSize.height()},
        {"sourceId", stencil.sourceId.toString()}, {"name", stencil.name},
        {"placement", QJsonObject{{"m11", m.m11()}, {"m12", m.m12()}, {"m21", m.m21()},
            {"m22", m.m22()}, {"dx", m.dx()}, {"dy", m.dy()}}}};
}

bool decodeCapture(const QJsonObject &object, CapturedStencil *stencil)
{
    if (!integer(object, "width", 1, 16384) || !integer(object, "height", 1, 16384) ||
        !decodePattern(object.value("pattern").toObject(), &stencil->pattern, true))
        return false;
    stencil->canvasSize = QSize(object.value("width").toInt(), object.value("height").toInt());
    const auto m = object.value("placement").toObject();
    for (const auto *key : {"m11", "m12", "m21", "m22", "dx", "dy"})
        if (!finiteNumber(m, key, -1e9, 1e9))
            return false;
    stencil->layerToCanvas = QTransform(m.value("m11").toDouble(), m.value("m12").toDouble(),
        m.value("m21").toDouble(), m.value("m22").toDouble(), m.value("dx").toDouble(), m.value("dy").toDouble());
    if ((object.contains("name") && !object.value("name").isString()) ||
        (object.contains("sourceId") && !object.value("sourceId").isString()))
        return false;
    stencil->name = object.value("name").toString();
    stencil->sourceId = QUuid(object.value("sourceId").toString());
    return validCapturedStencil(*stencil);
}

QJsonObject encodePaintRecord(const HistoryEntry &entry)
{
    const auto &layer = entry.paint;
    QJsonArray stops;
    for (const auto &stop : layer.colorStops)
        stops.append(QJsonObject{{"position", stop.first}, {"color", stop.second.name(QColor::HexArgb)}});
    QJsonArray captured;
    for (const auto &stencil : layer.paintedStencils)
        captured.append(encodeCapture(stencil));
    return {{"id", layer.id.toString()}, {"name", layer.name}, {"kind", int(layer.kind)},
        {"width", layer.size.width()}, {"height", layer.size.height()}, {"visible", layer.visible},
        {"opacity", layer.opacity}, {"x", layer.position.x()}, {"y", layer.position.y()},
        {"scale", layer.scale}, {"rotation", layer.rotation}, {"blend", int(layer.blend)},
        {"gradient", int(layer.gradient)}, {"colorStops", stops},
        {"passepartout", encodePassepartout(layer)},
        {"postprocess", encodePostprocess(layer)},
        {"start", QJsonObject{{"x", layer.gradientStart.x()}, {"y", layer.gradientStart.y()}}},
        {"end", QJsonObject{{"x", layer.gradientEnd.x()}, {"y", layer.gradientEnd.y()}}},
        {"pattern", encodePattern(layer.pattern, false)}, {"paintedStencils", captured},
        {"imageStencil", entry.imageStencil}, {"image", encodeImage(layer.image)}, {"mask", encodeImage(layer.mask)}};
}

bool decodePaintRecord(const QJsonObject &object, HistoryEntry *entry, int version)
{
    const bool editable = version >= 7;
    auto &layer = entry->paint;
    layer.id = QUuid(object.value("id").toString());
    if (layer.id.isNull() || !object.value("name").isString() || !object.value("visible").isBool() ||
        !object.value("imageStencil").isBool() || !integer(object, "kind", 0, version >= 9 ? 3 : version >= 8 ? 2 : 1) ||
        !integer(object, "width", 1, 16384) || !integer(object, "height", 1, 16384) ||
        !integer(object, "blend", 0, 3) || !integer(object, "gradient", 0, editable ? 2 : 1) ||
        !finiteNumber(object, "opacity", 0, 1) || !finiteNumber(object, "scale", 0.001, 100) ||
        !finiteNumber(object, "rotation", -360, 360) || !finiteNumber(object, "x", -1000000, 1000000) ||
        !finiteNumber(object, "y", -1000000, 1000000))
        return false;
    layer.size = QSize(object.value("width").toInt(), object.value("height").toInt());
    if (!validImageSize(layer.size) || !decodePattern(object.value("pattern").toObject(), &layer.pattern, false))
        return false;
    layer.name = object.value("name").toString();
    layer.kind = LayerKind(object.value("kind").toInt());
    if (!decodePassepartout(object.value("passepartout").toObject(), &layer)) return false;
    if (!decodePostprocess(object.value("postprocess").toObject(), &layer)) return false;
    layer.visible = object.value("visible").toBool();
    layer.opacity = object.value("opacity").toDouble();
    layer.position = {object.value("x").toDouble(), object.value("y").toDouble()};
    layer.scale = object.value("scale").toDouble();
    layer.rotation = object.value("rotation").toDouble();
    layer.blend = BlendMode(object.value("blend").toInt());
    layer.gradient = GradientKind(object.value("gradient").toInt());
    entry->imageStencil = object.value("imageStencil").toBool();
    if (editable) {
        if (!object.value("image").isString() || !object.value("mask").isString()) return false;
        layer.image = decodeImage(object.value("image").toString());
        layer.mask = decodeImage(object.value("mask").toString());
        if ((layer.kind == LayerKind::Image && layer.image.isNull()) ||
            (!object.value("image").toString().isEmpty() && layer.image.isNull()) ||
            (!object.value("mask").toString().isEmpty() && layer.mask.isNull())) return false;
    }
    const auto start = object.value("start").toObject();
    const auto end = object.value("end").toObject();
    for (const auto &point : {start, end})
        if (!finiteNumber(point, "x", -32768, 32768) || !finiteNumber(point, "y", -32768, 32768))
            return false;
    layer.gradientStart = {start.value("x").toDouble(), start.value("y").toDouble()};
    layer.gradientEnd = {end.value("x").toDouble(), end.value("y").toDouble()};
    if (!object.value("colorStops").isArray())
        return false;
    const auto stops = object.value("colorStops").toArray();
    if (stops.size() < 2 || stops.size() > 32)
        return false;
    layer.colorStops.clear();
    for (const auto &value : stops) {
        const auto stop = value.toObject();
        const QColor color(stop.value("color").toString());
        if (!finiteNumber(stop, "position", 0, 1) || !color.isValid())
            return false;
        layer.colorStops.append({stop.value("position").toDouble(), color});
    }
    if (!validGradient(layer) || !object.value("paintedStencils").isArray() ||
        object.value("paintedStencils").toArray().size() > 128)
        return false;
    layer.paintedStencils.clear();
    for (const auto &value : object.value("paintedStencils").toArray()) {
        CapturedStencil stencil;
        if (!decodeCapture(value.toObject(), &stencil))
            return false;
        layer.paintedStencils.append(stencil);
    }
    return true;
}

QJsonObject encodeHistoryEntry(const HistoryEntry &entry)
{
    QJsonArray stencils;
    for (const auto &mask : entry.stencils)
        stencils.append(QJsonObject{{"id", mask.id.toString()}, {"name", mask.name},
            {"enabled", mask.enabled}, {"pattern", encodePattern(mask.pattern, true)}});
    QJsonObject object{{"id", entry.id.toString()}, {"kind", int(entry.kind)}, {"title", entry.title},
        {"width", entry.canvasSize.width()}, {"height", entry.canvasSize.height()},
        {"recovered", entry.recovered}, {"stencils", stencils}, {"hasPaint", entry.hasPaint},
        {"layerOrder", QJsonArray::fromStringList(entry.layerOrder)}};
    if (entry.hasPaint)
        object["paint"] = encodePaintRecord(entry);
    QJsonArray fixed;
    for (const auto &capture : entry.fixedStencils) fixed.append(encodeCapture(capture));
    const auto &m = entry.captureTransform;
    object["fixedStencils"] = fixed;
    object["useActiveStencils"] = entry.useActiveStencils;
    object["capturePlacement"] = QJsonArray{m.m11(), m.m12(), m.m21(), m.m22(), m.dx(), m.dy()};
    return object;
}

bool decodeHistoryEntry(const QJsonObject &object, HistoryEntry *entry, int version)
{
    const bool editable = version >= 7;
    entry->id = QUuid(object.value("id").toString());
    if (entry->id.isNull() || !integer(object, "kind", 0, 6) || !object.value("title").isString() ||
        !integer(object, "width", 1, 16384) || !integer(object, "height", 1, 16384) ||
        !object.value("recovered").isBool() || !object.value("hasPaint").isBool() ||
        !object.value("stencils").isArray() || object.value("stencils").toArray().size() > 64 ||
        !object.value("layerOrder").isArray() || object.value("layerOrder").toArray().size() > 256)
        return false;
    entry->kind = HistoryKind(object.value("kind").toInt());
    entry->title = object.value("title").toString();
    entry->canvasSize = QSize(object.value("width").toInt(), object.value("height").toInt());
    entry->recovered = object.value("recovered").toBool();
    entry->hasPaint = object.value("hasPaint").toBool();
    if (!validImageSize(entry->canvasSize))
        return false;
    for (const auto &value : object.value("stencils").toArray()) {
        const auto stencil = value.toObject();
        CompositionMask mask;
        mask.id = QUuid(stencil.value("id").toString());
        if (mask.id.isNull() || !stencil.value("name").isString() || !stencil.value("enabled").isBool() ||
            !decodePattern(stencil.value("pattern").toObject(), &mask.pattern, true))
            return false;
        mask.name = stencil.value("name").toString();
        mask.enabled = stencil.value("enabled").toBool();
        entry->stencils.append(mask);
    }
    for (const auto &value : object.value("layerOrder").toArray()) {
        if (!value.isString())
            return false;
        entry->layerOrder.append(value.toString());
    }
    if (editable && entry->hasPaint) {
        if (!object.value("useActiveStencils").isBool() || !object.value("fixedStencils").isArray() ||
            object.value("fixedStencils").toArray().size() > 128 || !object.value("capturePlacement").isArray()) return false;
        const auto matrix = object.value("capturePlacement").toArray();
        if (matrix.size() != 6) return false;
        for (const auto &coefficient : matrix)
            if (!coefficient.isDouble() || !std::isfinite(coefficient.toDouble()) || std::abs(coefficient.toDouble()) > 1e9) return false;
        entry->captureTransform = QTransform(matrix[0].toDouble(), matrix[1].toDouble(), matrix[2].toDouble(),
            matrix[3].toDouble(), matrix[4].toDouble(), matrix[5].toDouble());
        if (!entry->captureTransform.isInvertible()) return false;
        entry->useActiveStencils = object.value("useActiveStencils").toBool();
        for (const auto &value : object.value("fixedStencils").toArray()) {
            CapturedStencil capture;
            if (!decodeCapture(value.toObject(), &capture)) return false;
            entry->fixedStencils.append(capture);
        }
    }
    return !entry->hasPaint || decodePaintRecord(object.value("paint").toObject(), entry, version);
}

} // namespace

bool validImageSize(const QSize &size)
{
    return size.width() > 0 && size.height() > 0 &&
           size.width() <= 16384 && size.height() <= 16384 &&
           qint64(size.width()) * size.height() <= 64000000;
}

bool saveProject(const QString &path, const DocumentState &source, QString *error)
{
    auto state = source;
    if (!validImageSize(state.canvasSize)) return fail(error, QStringLiteral("Invalid canvas dimensions."));
    prepareEditableHistory(state);
    if (!replayHistory(state, error)) return false;
    QJsonArray layers;
    for (const auto &layer : state.layers) {
        if (!validPattern(layer.pattern))
            return fail(error, QStringLiteral("A layer contains invalid pattern settings."));
        if (!validGradient(layer))
            return fail(error, QStringLiteral("A layer contains invalid gradient settings."));
        QJsonArray stops;
        for (const auto &stop : layer.colorStops)
            stops.append(QJsonObject{{"position", stop.first}, {"color", stop.second.name(QColor::HexArgb)}});
        const auto patternObject = encodePattern(layer.pattern, false);
        if (layer.paintedStencils.size() > 128)
            return fail(error, QStringLiteral("A layer exceeds the 128 captured stencil limit."));
        QJsonArray painted;
        for (const auto &stencil : layer.paintedStencils) {
            if (!validCapturedStencil(stencil))
                return fail(error, QStringLiteral("Invalid captured stencil."));
            painted.append(encodeCapture(stencil));
        }
        layers.append(QJsonObject{
            {"id", layer.id.toString()}, {"name", layer.name},
            {"kind", int(layer.kind)}, {"width", layer.size.width()},
            {"height", layer.size.height()}, {"image", encodeImage(layer.image)},
            {"mask", encodeImage(layer.mask)}, {"visible", layer.visible},
            {"opacity", layer.opacity}, {"x", layer.position.x()},
            {"y", layer.position.y()}, {"scale", layer.scale},
            {"rotation", layer.rotation}, {"blend", int(layer.blend)},
            {"gradient", int(layer.gradient)}, {"colorStops", stops},
            {"passepartout", encodePassepartout(layer)},
            {"postprocess", encodePostprocess(layer)},
            {"gradientStart", QJsonObject{{"x", layer.gradientStart.x()}, {"y", layer.gradientStart.y()}}},
            {"gradientEnd", QJsonObject{{"x", layer.gradientEnd.x()}, {"y", layer.gradientEnd.y()}}},
            {"pattern", patternObject}, {"paintedStencils", painted}
        });
    }
    if (state.masks.size() > 64)
        return fail(error, QStringLiteral("Use at most 64 composition masks."));
    QJsonArray masks;
    for (const auto &mask : state.masks) {
        if (!validPattern(mask.pattern) || mask.pattern.kind == PatternKind::None)
            return fail(error, QStringLiteral("A composition mask contains invalid pattern settings."));
        masks.append(QJsonObject{{"id", mask.id.toString()}, {"name", mask.name},
            {"enabled", mask.enabled}, {"pattern", encodePattern(mask.pattern, true)}});
    }
    if (state.history.size() > 100000 || !std::isfinite(state.physicalWidthMm) ||
        state.physicalWidthMm < 0 || state.physicalWidthMm > 1000000)
        return fail(error, QStringLiteral("Invalid recipe history or physical canvas size."));
    QJsonArray history;
    for (const auto &entry : state.history)
        history.append(encodeHistoryEntry(entry));
    const QJsonObject root{
        {"format", "artgui"}, {"version", 10},
        {"width", state.canvasSize.width()}, {"height", state.canvasSize.height()},
        {"selectedId", state.selectedId.toString()}, {"layers", layers},
        {"masks", masks}, {"selectedMaskId", state.selectedMaskId.toString()},
        {"history", history}, {"historyRecovered", state.historyRecovered}, {"physicalWidthMm", state.physicalWidthMm},
        {"selectedStepId", state.selectedStepId.toString()}
    };
    const QByteArray bytes = QJsonDocument(root).toJson(QJsonDocument::Indented);
    if (bytes.size() > 256 * 1024 * 1024)
        return fail(error, QStringLiteral("Project exceeds the 256 MB file limit. Reduce the size or number of images."));
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return fail(error, file.errorString());
    if (file.write(bytes) != bytes.size() || !file.commit())
        return fail(error, file.errorString());
    return true;
}

bool loadProject(const QString &path, DocumentState *state, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(error, file.errorString());
    if (file.size() > 256 * 1024 * 1024)
        return fail(error, QStringLiteral("Project exceeds the 256 MB file limit."));
    QJsonParseError parseError;
    const auto json = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !json.isObject())
        return fail(error, QStringLiteral("Invalid project JSON: ") + parseError.errorString());
    const auto root = json.object();
    if (root.value("format") != QJsonValue("artgui") ||
        !integer(root, "version", 1, 10))
        return fail(error, QStringLiteral("Unsupported project format or version."));
    if (!integer(root, "width", 1, 16384) || !integer(root, "height", 1, 16384))
        return fail(error, QStringLiteral("Invalid canvas size."));
    DocumentState loaded;
    const int version = root.value("version").toInt();
    loaded.editableHistory = version >= 7;
    loaded.canvasSize = QSize(root.value("width").toInt(), root.value("height").toInt());
    if (!validImageSize(loaded.canvasSize))
        return fail(error, QStringLiteral("Canvas exceeds the 64 megapixel limit."));
    if (!root.value("layers").isArray() || root.value("layers").toArray().size() > 256)
        return fail(error, QStringLiteral("Invalid layer list (maximum 256 layers)."));
    QSet<QUuid> ids;
    for (const auto &entry : root.value("layers").toArray()) {
        const auto object = entry.toObject();
        Layer layer;
        layer.id = QUuid(object.value("id").toString());
        if (layer.id.isNull() || ids.contains(layer.id) ||
            !object.value("name").isString() || !object.value("visible").isBool() ||
            !object.value("image").isString() || !object.value("mask").isString() ||
            !integer(object, "kind", 0, version >= 9 ? 3 : version >= 8 ? 2 : 1) || !integer(object, "gradient", 0, loaded.editableHistory ? 2 : 1) ||
            !integer(object, "blend", 0, 3) ||
            !integer(object, "width", 1, 16384) || !integer(object, "height", 1, 16384) ||
            !finiteNumber(object, "opacity", 0, 1) ||
            !finiteNumber(object, "scale", 0.001, 100) ||
            !finiteNumber(object, "rotation", -360, 360) ||
            !finiteNumber(object, "x", -1000000, 1000000) ||
            !finiteNumber(object, "y", -1000000, 1000000))
            return fail(error, QStringLiteral("Invalid layer properties."));
        ids.insert(layer.id);
        layer.name = object.value("name").toString();
        layer.kind = LayerKind(object.value("kind").toInt());
        layer.size = QSize(object.value("width").toInt(), object.value("height").toInt());
        if (!validImageSize(layer.size))
            return fail(error, QStringLiteral("A layer exceeds the 64 megapixel limit."));
        if (!decodePassepartout(object.value("passepartout").toObject(), &layer))
            return fail(error, QStringLiteral("Invalid passepartout margins or color."));
        if (!decodePostprocess(object.value("postprocess").toObject(), &layer))
            return fail(error, QStringLiteral("Invalid postprocess settings."));
        const auto imageData = object.value("image").toString();
        const auto maskData = object.value("mask").toString();
        layer.image = decodeImage(imageData);
        layer.mask = decodeImage(maskData);
        if ((layer.kind == LayerKind::Image && layer.image.isNull()) ||
            (!imageData.isEmpty() && layer.image.isNull()) ||
            (!maskData.isEmpty() && layer.mask.isNull()))
            return fail(error, QStringLiteral("A layer contains invalid image data."));
        layer.visible = object.value("visible").toBool();
        layer.opacity = object.value("opacity").toDouble();
        layer.position = QPointF(object.value("x").toDouble(), object.value("y").toDouble());
        layer.scale = object.value("scale").toDouble();
        layer.rotation = object.value("rotation").toDouble();
        layer.blend = BlendMode(object.value("blend").toInt());
        layer.gradient = GradientKind(object.value("gradient").toInt());
        if (root.value("version").toInt() < 3) {
            const QColor first(object.value("firstColor").toString());
            const QColor second(object.value("secondColor").toString());
            if (!first.isValid() || !second.isValid() || !finiteNumber(object, "angle", -360, 360))
                return fail(error, QStringLiteral("Invalid legacy gradient settings."));
            migrateLegacyGradient(layer, first, second, object.value("angle").toDouble());
        } else {
            if (!object.value("colorStops").isArray())
                return fail(error, QStringLiteral("Missing gradient colors."));
            const auto stops = object.value("colorStops").toArray();
            if (stops.size() < 2 || stops.size() > 32)
                return fail(error, QStringLiteral("Use between 2 and 32 gradient colors."));
            layer.colorStops.clear();
            for (const auto &entry : stops) {
                const auto stop = entry.toObject();
                const QColor color(stop.value("color").toString());
                if (!finiteNumber(stop, "position", 0, 1) || !color.isValid())
                    return fail(error, QStringLiteral("Invalid gradient color stop."));
                layer.colorStops.append({stop.value("position").toDouble(), color});
            }
            const auto start = object.value("gradientStart").toObject();
            const auto end = object.value("gradientEnd").toObject();
            for (const auto &point : {start, end})
                if (!finiteNumber(point, "x", -32768, 32768) || !finiteNumber(point, "y", -32768, 32768))
                    return fail(error, QStringLiteral("Invalid gradient placement."));
            layer.gradientStart = {start.value("x").toDouble(), start.value("y").toDouble()};
            layer.gradientEnd = {end.value("x").toDouble(), end.value("y").toDouble()};
        }
        if (!validGradient(layer))
            return fail(error, QStringLiteral("Gradient colors must be ordered from 0 to 100%, with distinct placement handles."));
        // Version 1 projects predate procedural stencils and keep them off.
        if (root.value("version").toInt() >= 2) {
            if (!object.value("pattern").isObject())
                return fail(error, QStringLiteral("Missing pattern settings."));
            const auto pattern = object.value("pattern").toObject();
            if (!decodePattern(pattern, &layer.pattern, false))
                return fail(error, QStringLiteral("Invalid pattern settings."));
        }
        if (root.value("version").toInt() >= 5) {
            if (!object.value("paintedStencils").isArray() || object.value("paintedStencils").toArray().size() > 128)
                return fail(error, QStringLiteral("Invalid captured stencil list."));
            for (const auto &entry : object.value("paintedStencils").toArray()) {
                const auto painted = entry.toObject();
                CapturedStencil stencil;
                if (!decodeCapture(painted, &stencil))
                    return fail(error, QStringLiteral("Invalid captured stencil data."));
                layer.paintedStencils.append(stencil);
            }
        }
        loaded.layers.append(layer);
    }
    loaded.selectedId = QUuid(root.value("selectedId").toString());
    if (!ids.contains(loaded.selectedId))
        loaded.selectedId = loaded.layers.isEmpty() ? QUuid{} : loaded.layers.last().id;
    if (root.value("version").toInt() >= 4) {
        if (!root.value("masks").isArray() || root.value("masks").toArray().size() > 64)
            return fail(error, QStringLiteral("Invalid composition mask list (maximum 64 masks)."));
        QSet<QUuid> maskIds;
        for (const auto &entry : root.value("masks").toArray()) {
            const auto object = entry.toObject();
            CompositionMask mask;
            mask.id = QUuid(object.value("id").toString());
            if (mask.id.isNull() || maskIds.contains(mask.id) || ids.contains(mask.id) ||
                !object.value("name").isString() || !object.value("enabled").isBool() ||
                !object.value("pattern").isObject() ||
                !decodePattern(object.value("pattern").toObject(), &mask.pattern, true))
                return fail(error, QStringLiteral("Invalid composition mask."));
            maskIds.insert(mask.id);
            mask.name = object.value("name").toString();
            mask.enabled = object.value("enabled").toBool();
            loaded.masks.append(mask);
        }
        loaded.selectedMaskId = QUuid(root.value("selectedMaskId").toString());
        if (!maskIds.contains(loaded.selectedMaskId))
            loaded.selectedMaskId = loaded.masks.isEmpty() ? QUuid{} : loaded.masks.last().id;
    }
    if (root.value("version").toInt() >= 6) {
        if (!root.value("history").isArray() || root.value("history").toArray().size() > 100000 ||
            !root.value("historyRecovered").isBool() || !finiteNumber(root, "physicalWidthMm", 0, 1000000))
            return fail(error, QStringLiteral("Invalid recipe history."));
        loaded.historyRecovered = root.value("historyRecovered").toBool();
        loaded.physicalWidthMm = root.value("physicalWidthMm").toDouble();
        QSet<QUuid> historyIds;
        for (const auto &value : root.value("history").toArray()) {
            HistoryEntry entry;
            if (!decodeHistoryEntry(value.toObject(), &entry, version) || historyIds.contains(entry.id))
                return fail(error, QStringLiteral("Invalid history step."));
            historyIds.insert(entry.id);
            loaded.history.append(entry);
        }
    } else if (!loaded.layers.isEmpty() || !loaded.masks.isEmpty()) {
        recoverHistory(loaded);
    }
    loaded.selectedStepId = QUuid(root.value("selectedStepId").toString());
    prepareEditableHistory(loaded);
    if (!replayHistory(loaded, error)) return false;
    *state = std::move(loaded);
    return true;
}

} // namespace artgui
