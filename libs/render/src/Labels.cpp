// The words and dots of a scene as surfaces: each character is a few lines on a grid, drawn as
// thin rectangles with a round dot at every corner and end, in the plane of the screen.

#include "twintailor/render/Labels.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>

#include "Geometry.h"
#include "twintailor/render/SceneOf.h"

namespace twintailor::render {

namespace {

constexpr double textPixels = 15.0;    // how tall a digit is on the screen, in pixels of the screen's own scale
constexpr double strokePixels = 1.9;   // how thick a stroke is
constexpr double outlinePixels = 1.3;  // how far the outline reaches round a stroke
constexpr double gapPixels = 7.0;      // between the place and the words
constexpr double gridHeight = 6.0;     // the grid a digit is drawn on: 4 wide, 6 tall
constexpr double gap = 1.6;            // between characters, in grid units
constexpr int roundSides = 10;         // of the dot at a corner of a stroke
constexpr double behindPixels = 1.0;   // how far behind the words their outline lies, so that the words are on top
constexpr Colour outlineColour{0.03F, 0.04F, 0.06F, 0.55F};

constexpr double rimPixels = 1.7;
constexpr Colour rimColour{0.97F, 0.98F, 1.0F, 1.0F};

using Line = std::vector<Vec2>;  // a line of the grid through these points

// Points along an ellipse from one angle to another, in degrees counter-clockwise from the right.
Line arc(double cx,
         double cy,
         double rx,
         double ry,
         double from,
         double to) {
    const int steps = std::max(4, static_cast<int>(std::ceil(std::abs(to - from) / 15.0)));
    Line points;
    for (int i = 0; i <= steps; ++i) {
        const double angle = (from + (to - from) * i / steps) * std::numbers::pi / 180.0;
        points.push_back({cx + rx * std::cos(angle), cy + ry * std::sin(angle)});
    }
    return points;
}
Line joined(Line first,
            const Line& then) {
    first.insert(first.end(), then.begin(), then.end());
    return first;
}
Line turned(const Line& line) {  // half a turn about the middle of a digit
    Line round;
    for (const Vec2& p : line) {
        round.push_back({4.0 - p.x, 6.0 - p.y});
    }
    return round;
}

struct Glyph {
    double width = 0.0;
    std::vector<Line> lines;
};

// The shape of a character: none for one it has none for.
std::optional<Glyph> glyphOf(char c) {
    switch (c) {
    case '0': return Glyph{4.0, {arc(2, 3, 1.9, 3, 0, 360)}};
    case '1': return Glyph{4.0, {{{0.7, 4.9}, {2.2, 6.0}, {2.2, 0.0}}}};
    case '2': return Glyph{4.0, {joined(arc(2, 4.2, 1.8, 1.8, 160, -40), {{0.0, 0.0}, {4.0, 0.0}})}};
    case '3': return Glyph{4.0, {joined(arc(2, 4.5, 1.6, 1.5, 150, -90), arc(2, 1.6, 1.9, 1.6, 90, -150))}};
    case '4': return Glyph{4.0, {{{2.9, 0.0}, {2.9, 6.0}, {0.0, 1.9}, {4.0, 1.9}}}};
    case '5': return Glyph{4.0, {joined({{3.7, 6.0}, {0.7, 6.0}}, arc(1.9, 2.0, 1.9, 2.0, 135, -150))}};
    case '6': return Glyph{4.0, {arc(3.5, 2.4, 3.4, 3.6, 100, 180), arc(2, 2, 1.9, 2.0, 0, 360)}};
    case '7': return Glyph{4.0, {{{0.0, 6.0}, {4.0, 6.0}, {1.5, 0.0}}}};
    case '8': return Glyph{4.0, {arc(2, 4.55, 1.55, 1.45, 0, 360), arc(2, 1.55, 1.85, 1.55, 0, 360)}};
    case '9': return Glyph{4.0, {turned(arc(3.5, 2.4, 3.4, 3.6, 100, 180)), turned(arc(2, 2, 1.9, 2.0, 0, 360))}};
    case '.': return Glyph{0.2, {{{0.1, 0.0}, {0.1, 0.0}}}};
    case 'c': return Glyph{4.0, {arc(2, 2, 1.9, 2.0, 45, 315)}};
    case 'm':
        return Glyph{6.4,
                     {{{0.0, 0.0}, {0.0, 4.0}},
                      joined(arc(1.6, 2.6, 1.6, 1.4, 180, 0), {{3.2, 0.0}}),
                      joined(arc(4.8, 2.6, 1.6, 1.4, 180, 0), {{6.4, 0.0}})}};
    case ' ': return Glyph{1.6, {}};
    default: return std::nullopt;
    }
}

// The grid in space: where its corner is, and a step along each of its two directions, in cm.
struct Writing {
    Vec3 origin, right, up;
    Vec3 at(Vec2 p) const { return origin + right * p.x + up * p.y; }
};

// A round dot, flat to the writing.
void addDot(Surface& into,
            const Writing& writing,
            Vec2 at,
            double radius) {
    const auto first = static_cast<std::uint32_t>(into.points.size());
    into.points.push_back(pointOf(writing.at(at)));
    for (int i = 0; i < roundSides; ++i) {
        const double angle = 2.0 * std::numbers::pi * i / roundSides;
        into.points.push_back(pointOf(writing.at({at.x + radius * std::cos(angle), at.y + radius * std::sin(angle)})));
        into.triangles.insert(into.triangles.end(), {first, first + 1 + static_cast<std::uint32_t>(i),
                                                     first + 1 + static_cast<std::uint32_t>((i + 1) % roundSides)});
    }
}

// A line of the grid, `thickness` wide, with round ends and corners.
void addLine(Surface& into,
             const Writing& writing,
             const Line& line,
             double thickness) {
    const double half = thickness / 2.0;
    for (std::size_t i = 0; i < line.size(); ++i) {
        addDot(into, writing, line[i], half);
        if (i + 1 == line.size()) {
            break;
        }
        const Vec2 a = line[i];
        const Vec2 b = line[i + 1];
        const double reach = std::hypot(b.x - a.x, b.y - a.y);
        if (reach < 1e-9) {
            continue;
        }
        const Vec2 side{-(b.y - a.y) / reach * half, (b.x - a.x) / reach * half};
        const auto first = static_cast<std::uint32_t>(into.points.size());
        for (const Vec2 corner : {Vec2{a.x - side.x, a.y - side.y}, Vec2{b.x - side.x, b.y - side.y}, Vec2{b.x + side.x, b.y + side.y},
                                  Vec2{a.x + side.x, a.y + side.y}}) {
            into.points.push_back(pointOf(writing.at(corner)));
        }
        into.triangles.insert(into.triangles.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
    }
}

void put(std::vector<Surface>& overlay,
         Surface surface) {
    if (surface.triangles.empty()) {
        return;
    }
    surface.normals = normalsOf(surface.points, surface.triangles);
    overlay.push_back(std::move(surface));
}

// Whether a surface with this normal at `at` faces the eye.
bool facesEye(const View& view,
              Vec3 at,
              const Point& normal) {
    return dot(spaceOf(normal), normalized(view.eye - at)) > 0.0;
}

// Space covered by one pixel of the screen's own scale, at the depth of a place; none behind the eye.
std::optional<double> perPixelAt(const View& view,
                                 Vec3 at,
                                 double pixel) {
    const double depth = dot(at - view.eye, view.forward);
    if (depth <= 1e-3) {
        return std::nullopt;
    }
    return depth / view.focal * pixel;
}

}  // namespace

void addLabels(std::vector<Surface>& overlay,
               const std::vector<Label>& labels,
               const View& view,
               double pixel) {
    for (const Label& label : labels) {
        if (label.places.empty() || label.text.empty()) {
            continue;
        }
        const Vec3 eye = view.eye;
        const Vec3 at =
            spaceOf(*std::ranges::min_element(label.places, {}, [&](const Point& place) { return length(spaceOf(place) - eye); }));
        const std::optional<double> perPixel = perPixelAt(view, at, pixel);
        if (!perPixel) {
            continue;
        }
        if (std::ranges::any_of(label.facing, [&](const Point& normal) { return !facesEye(view, at, normal); })) {
            continue;
        }

        double width = 0.0;
        std::vector<std::pair<Glyph, double>> placed;  // each glyph with where it starts
        for (const char c : label.text) {
            const std::optional<Glyph> glyph = glyphOf(c);
            if (!glyph) {
                continue;
            }
            placed.emplace_back(*glyph, width);
            width += glyph->width + gap;
        }
        if (placed.empty()) {
            continue;
        }
        width -= gap;

        const double unit = textPixels / gridHeight * *perPixel;  // cm
        const double away = gapPixels * *perPixel;
        // The middle of the words, beside the place.
        const Vec3 middle =
            label.beside == Beside::Below ? at - view.up * (gridHeight / 2.0 * unit + away) : at + view.right * (width / 2.0 * unit + away);
        const Vec3 nearer = normalized(view.eye - at) * (behindPixels * *perPixel);
        const Writing words{.origin = middle + nearer - view.right * (width / 2.0 * unit) - view.up * (gridHeight / 2.0 * unit),
                            .right = view.right * unit,
                            .up = view.up * unit};
        const Writing back{.origin = words.origin - nearer, .right = words.right, .up = words.up};
        const double stroke = strokePixels / textPixels * gridHeight;
        const double edge = outlinePixels / textPixels * gridHeight;
        Surface outline{.colour = outlineColour, .lit = false};
        Surface text{.colour = label.colour, .lit = false};
        for (const auto& [glyph, start] : placed) {
            for (const Line& line : glyph.lines) {
                Line moved;
                for (const Vec2& p : line) {
                    moved.push_back({p.x + start, p.y});
                }
                addLine(outline, back, moved, stroke + 2.0 * edge);
                addLine(text, words, moved, stroke);
            }
        }
        put(overlay, std::move(outline));
        put(overlay, std::move(text));
    }
}

void addMarkers(std::vector<Surface>& overlay,
                const std::vector<Marker>& markers,
                const View& view,
                double pixel) {
    for (const Marker& marker : markers) {
        const Vec3 at = spaceOf(marker.place);
        const std::optional<double> perPixel = perPixelAt(view, at, pixel);
        if (!perPixel) {
            continue;
        }
        if (marker.facing && !facesEye(view, at, *marker.facing)) {
            continue;
        }
        const Vec3 nearer = normalized(view.eye - at) * (behindPixels * *perPixel);
        const Writing flat{.origin = at, .right = view.right * *perPixel, .up = view.up * *perPixel};
        const Writing front{.origin = at + nearer, .right = flat.right, .up = flat.up};
        if (marker.rim) {
            Surface rim{.colour = rimColour, .lit = false};
            addDot(rim, flat, {0.0, 0.0}, marker.radius + rimPixels);
            put(overlay, std::move(rim));
        }
        Surface middle{.colour = marker.colour, .lit = false};
        addDot(middle, front, {0.0, 0.0}, marker.radius);
        put(overlay, std::move(middle));
    }
}

}  // namespace twintailor::render
