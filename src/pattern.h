#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace artgui {

enum class PatternKind { None, Stripes, Rings, Waves };

// Distances are output pixels for composition masks, or local pixels for legacy
// layer stencils. Spacing is the repeat period: stripe thickness plus gap.
struct PatternSettings {
    PatternKind kind = PatternKind::None;
    double spacing = 24.0;
    double thickness = 9.0;
    double angle = 0.0;
    double offsetX = 0.0;
    double offsetY = 0.0;
    double amplitude = 18.0;
    double wavelength = 160.0;
    bool inverted = false;
    // Corner pin: displacement of the stencil sheet's corners from the canvas
    // corners (top-left, top-right, bottom-right, bottom-left; x, y pairs).
    // All zero means undistorted. The strips' center lines follow the
    // perspective mapping and continue beyond the pinned corners; like tape,
    // each strip keeps its thickness, so only the gaps change.
    std::array<double, 8> corners{};

    double gap() const { return spacing - thickness; }
    bool distorted() const
    {
        return std::any_of(corners.begin(), corners.end(), [](double v) { return v != 0.0; });
    }
};

struct PatternPoint { double x = 0.0, y = 0.0; };

// Row-major 3x3 matrix acting on homogeneous points (x, y, 1).
using Homography = std::array<double, 9>;

inline std::array<PatternPoint, 4> cornerPositions(const PatternSettings &pattern, double width, double height)
{
    const auto &c = pattern.corners;
    return {{{c[0], c[1]}, {width + c[2], c[3]}, {width + c[4], height + c[5]}, {c[6], height + c[7]}}};
}

// The sheet must stay a strictly convex quad with the canvas' orientation.
// Then the projective mapping is one-to-one inside it, and pixels beyond its
// vanishing line can be detected by a non-positive homogeneous coordinate.
inline bool validCornerPin(const PatternSettings &pattern, double width, double height)
{
    for (double value : pattern.corners)
        if (!std::isfinite(value) || std::abs(value) > 1000000.0)
            return false;
    if (!pattern.distorted())
        return true;
    const auto p = cornerPositions(pattern, width, height);
    const double minimumArea = 1e-6 * width * height;
    for (int i = 0; i < 4; ++i) {
        const auto &a = p[i], &b = p[(i + 1) % 4], &c = p[(i + 2) % 4];
        if ((b.x - a.x) * (c.y - b.y) - (b.y - a.y) * (c.x - b.x) <= minimumArea)
            return false;
    }
    return true;
}

inline PatternPoint mapPoint(const Homography &m, double x, double y)
{
    const double w = m[6] * x + m[7] * y + m[8];
    return {(m[0] * x + m[1] * y + m[2]) / w, (m[3] * x + m[4] * y + m[5]) / w};
}

// Maps the undistorted canvas rectangle onto the pinned quad (Heckbert's
// square-to-quad construction, scaled from the unit square to width x height).
inline Homography cornerPinTransform(const PatternSettings &pattern, double width, double height)
{
    const auto p = cornerPositions(pattern, width, height);
    const double dx1 = p[1].x - p[2].x, dx2 = p[3].x - p[2].x, dx3 = p[0].x - p[1].x + p[2].x - p[3].x;
    const double dy1 = p[1].y - p[2].y, dy2 = p[3].y - p[2].y, dy3 = p[0].y - p[1].y + p[2].y - p[3].y;
    const double det = dx1 * dy2 - dx2 * dy1;
    // A parallelogram (dx3 = dy3 = 0) yields g = h = 0: an affine mapping.
    const double g = (dx3 * dy2 - dx2 * dy3) / det;
    const double h = (dx1 * dy3 - dx3 * dy1) / det;
    return {(p[1].x - p[0].x + g * p[1].x) / width, (p[3].x - p[0].x + h * p[3].x) / height, p[0].x,
            (p[1].y - p[0].y + g * p[1].y) / width, (p[3].y - p[0].y + h * p[3].y) / height, p[0].y,
            g / width, h / height, 1.0};
}

inline Homography inverted(const Homography &m)
{
    // Adjugate; the overall scale of a homography is irrelevant, so no division
    // by the determinant is needed. Its sign is fixed by the sampler.
    return {m[4] * m[8] - m[5] * m[7], m[2] * m[7] - m[1] * m[8], m[1] * m[5] - m[2] * m[4],
            m[5] * m[6] - m[3] * m[8], m[0] * m[8] - m[2] * m[6], m[2] * m[3] - m[0] * m[5],
            m[3] * m[7] - m[4] * m[6], m[1] * m[6] - m[0] * m[7], m[0] * m[4] - m[1] * m[3]};
}

inline bool validPattern(const PatternSettings &pattern)
{
    const auto inRange = [](double value, double minimum, double maximum) {
        return std::isfinite(value) && value >= minimum && value <= maximum;
    };
    return int(pattern.kind) >= 0 && int(pattern.kind) <= 3 &&
           inRange(pattern.spacing, 0.5, 8192.0) &&
           inRange(pattern.thickness, 0.5, 4096.0) &&
           inRange(pattern.gap(), 0.0, 4096.0) &&
           inRange(pattern.angle, -360.0, 360.0) &&
           inRange(pattern.offsetX, -1000000.0, 1000000.0) &&
           inRange(pattern.offsetY, -1000000.0, 1000000.0) &&
           inRange(pattern.amplitude, 0.0, 2048.0) &&
           inRange(pattern.wavelength, 2.0, 4096.0) &&
           std::all_of(pattern.corners.begin(), pattern.corners.end(),
                       [&inRange](double v) { return inRange(v, -1000000.0, 1000000.0); });
}

// Independent of Qt so sampling can be tested without a window or graphics
// backend. Coverage is evaluated at pixel centers and box-filtered across one
// output pixel, so band edges stay smooth even where a corner pin compresses
// the pattern.
class PatternSampler {
public:
    // pixelSize: how many pattern-canvas pixels one sampled pixel spans, e.g.
    // 4 for a quarter-resolution preview; band edges are filtered over it.
    PatternSampler(const PatternSettings &pattern, double width, double height, double pixelSize = 1.0)
        : m_pattern(pattern), m_pixelSize(pixelSize), m_centerX(width / 2.0 + pattern.offsetX),
          m_centerY(height / 2.0 + pattern.offsetY),
          m_cos(std::cos(pattern.angle * pi / 180.0)),
          m_sin(std::sin(pattern.angle * pi / 180.0))
    {
        // An invalid pin (e.g. from a hand-edited file) is ignored rather than
        // producing a folded, mirrored pattern.
        m_distorted = pattern.distorted() && validCornerPin(pattern, width, height);
        if (!m_distorted)
            return;
        m_canvasToPattern = inverted(cornerPinTransform(pattern, width, height));
        // Normalize the sign so that w > 0 inside the sheet (at its center).
        const auto p = cornerPositions(pattern, width, height);
        const double cx = (p[0].x + p[1].x + p[2].x + p[3].x) / 4.0;
        const double cy = (p[0].y + p[1].y + p[2].y + p[3].y) / 4.0;
        if (m_canvasToPattern[6] * cx + m_canvasToPattern[7] * cy + m_canvasToPattern[8] < 0)
            for (double &value : m_canvasToPattern)
                value = -value;
    }

    double coverage(double x, double y) const
    {
        if (m_pattern.kind == PatternKind::None)
            return 1.0;
        // Pattern-space position and its derivatives with respect to output
        // pixels (the Jacobian). Undistorted, this is the identity.
        double px = x, py = y;
        double j00 = 1.0, j01 = 0.0, j10 = 0.0, j11 = 1.0;
        if (m_distorted) {
            const auto &m = m_canvasToPattern;
            const double w = m[6] * x + m[7] * y + m[8];
            // Towards the vanishing line the strips converge until the tape
            // overlaps completely; beyond it the sheet has no image.
            if (w <= 1e-12 * (std::abs(m[6]) + std::abs(m[7]) + std::abs(m[8])))
                return result(1.0);
            px = (m[0] * x + m[1] * y + m[2]) / w;
            py = (m[3] * x + m[4] * y + m[5]) / w;
            j00 = (m[0] - px * m[6]) / w; j01 = (m[1] - px * m[7]) / w;
            j10 = (m[3] - py * m[6]) / w; j11 = (m[4] - py * m[7]) / w;
        }
        const double dx = px - m_centerX;
        const double dy = py - m_centerY;
        const double u = m_cos * dx + m_sin * dy;
        const double v = -m_sin * dx + m_cos * dy;
        // coordinate is the value whose period defines the bands; (gu, gv) is
        // its gradient in rotated pattern space.
        double coordinate = u;
        double gu = 1.0, gv = 0.0;
        if (m_pattern.kind == PatternKind::Rings) {
            coordinate = std::hypot(u, v);
            if (coordinate > 0) { gu = u / coordinate; gv = v / coordinate; }
        } else if (m_pattern.kind == PatternKind::Waves) {
            const double frequency = 2.0 * pi / m_pattern.wavelength;
            coordinate -= m_pattern.amplitude * std::sin(v * frequency);
            gv = -m_pattern.amplitude * frequency * std::cos(v * frequency);
        }
        // Chain rule: rotate back to pattern x/y, then through the Jacobian.
        // gradient is how far coordinate moves per canvas pixel.
        const double gx = m_cos * gu - m_sin * gv;
        const double gy = m_sin * gu + m_cos * gv;
        const double gradient = std::hypot(gx * j00 + gy * j10, gx * j01 + gy * j11);
        return result(tapeCoverage(coordinate, gradient));
    }

private:
    double result(double alpha) const { return m_pattern.inverted ? 1.0 - alpha : alpha; }

    // Bands are tape: every strip keeps its thickness in canvas pixels, and a
    // distortion only moves and bends the strips' center lines, so it changes
    // the gaps. Dividing by the gradient converts pattern distances to canvas
    // pixels (to first order), giving the local spacing in canvas pixels.
    // Where strips get closer than their width the tape overlaps and covers.
    double tapeCoverage(double coordinate, double gradient) const
    {
        gradient = std::max(gradient, 1e-12);
        return bandCoverage(coordinate / gradient, m_pattern.spacing / gradient, m_pattern.thickness);
    }

    // Fraction of the pixel [position - pixelSize/2, position + pixelSize/2]
    // covered by bands of width thickness centered on multiples of spacing.
    // Uses the band indicator's integral, so any number of bands inside the
    // pixel is averaged exactly. For a pixel smaller than band and gap this is
    // a linear ramp across each edge.
    double bandCoverage(double position, double spacing, double thickness) const
    {
        if (thickness >= spacing)
            return 1.0;
        if (m_pixelSize > 1e6 * spacing)
            return thickness / spacing;
        const double d = std::remainder(position, spacing);
        const auto integral = [spacing, thickness](double t) {
            const double shifted = t + thickness / 2.0;
            const double periods = std::floor(shifted / spacing);
            return periods * thickness + std::min(shifted - periods * spacing, thickness);
        };
        return std::clamp((integral(d + m_pixelSize / 2.0) - integral(d - m_pixelSize / 2.0)) / m_pixelSize, 0.0, 1.0);
    }

    static constexpr double pi = 3.14159265358979323846;
    PatternSettings m_pattern;
    double m_pixelSize;
    double m_centerX;
    double m_centerY;
    double m_cos;
    double m_sin;
    bool m_distorted = false;
    Homography m_canvasToPattern{};
};

} // namespace artgui
