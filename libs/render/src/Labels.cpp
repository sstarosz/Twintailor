// The words of a scene as surfaces: each character is a few strokes on a grid, drawn as thin
// rectangles in the plane of the screen.

#include "twintailor/render/Labels.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

#include "Geometry.h"
#include "twintailor/render/SceneOf.h"

namespace twintailor::render {

namespace {

constexpr double textPixels = 14.0;    // how tall a digit is on the screen, in pixels of the screen's own scale
constexpr double strokeUnits = 0.85;   // how thick a stroke is, in grid units
constexpr double gridHeight = 6.0;     // the grid a digit is drawn on: 4 wide, 6 tall
constexpr double gap = 2.0;            // between characters
constexpr double padUnits = 2.2;       // of the plate round the words
constexpr double plateBehind = 1.5;    // pixels the plate is farther from the eye than the words, so that the words are on top
constexpr Colour plateColour{0.07F, 0.08F, 0.10F, 1.0F};

struct Stroke {
    double fromX, fromY, toX, toY;
};

// The seven segments of a digit, as strokes on the grid; a digit has some of them.
constexpr std::array<Stroke, 7> segments{{{0, 6, 4, 6}, {4, 6, 4, 3}, {4, 3, 4, 0}, {0, 0, 4, 0}, {0, 3, 0, 0}, {0, 6, 0, 3}, {0, 3, 4, 3}}};
constexpr std::array<unsigned, 10> digitSegments{0b0111111, 0b0000110, 0b1011011, 0b1001111, 0b1100110, 0b1101101, 0b1111101, 0b0000111, 0b1111111, 0b1101111};

struct Glyph {
    double width = 0.0;
    std::vector<Stroke> strokes;
};

// The shape of a character: none for one it has none for.
std::optional<Glyph> glyphOf(char c) {
    if (c >= '0' && c <= '9') {
        Glyph glyph{.width = 4.0, .strokes = {}};
        for (std::size_t i = 0; i < segments.size(); ++i)
            if ((digitSegments[static_cast<std::size_t>(c - '0')] >> i) & 1U) glyph.strokes.push_back(segments[i]);
        return glyph;
    }
    switch (c) {
    case '.': return Glyph{.width = 1.0, .strokes = {{0.5, 0, 0.5, 0.2}}};
    case 'c': return Glyph{.width = 4.0, .strokes = {{4, 4, 0, 4}, {0, 4, 0, 0}, {0, 0, 4, 0}}};
    case 'm': return Glyph{.width = 4.0, .strokes = {{0, 0, 0, 4}, {0, 4, 4, 4}, {4, 4, 4, 0}, {2, 4, 2, 0}}};
    case ' ': return Glyph{.width = 2.0, .strokes = {}};
    default: return std::nullopt;
    }
}

// The corners of a thin rectangle along a stroke, from the grid to space.
struct Writing {
    Vec3 origin, right, up;  // the grid's corner and its steps, a unit each, in cm
    Vec3 at(double x, double y) const { return origin + right * x + up * y; }
};

void addStroke(Surface& into, const Writing& writing, const Stroke& stroke, double xOffset) {
    const double dx = stroke.toX - stroke.fromX, dy = stroke.toY - stroke.fromY;
    const double reach = std::hypot(dx, dy);
    const double along = reach > 0.0 ? 1.0 / reach : 0.0;
    const double half = strokeUnits / 2.0;
    const double ax = dx * along * half, ay = dy * along * half;  // half a thickness on along the stroke: square ends
    const double nx = -ay, ny = ax;                               // and across it
    const double x0 = stroke.fromX + xOffset - ax, y0 = stroke.fromY - ay, x1 = stroke.toX + xOffset + ax, y1 = stroke.toY + ay;
    const auto first = static_cast<std::uint32_t>(into.points.size());
    for (const Vec3 corner : {writing.at(x0 - nx, y0 - ny), writing.at(x1 - nx, y1 - ny), writing.at(x1 + nx, y1 + ny), writing.at(x0 + nx, y0 + ny)})
        into.points.push_back(pointOf(corner));
    into.triangles.insert(into.triangles.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
}

} // namespace

void addLabels(std::vector<Surface>& overlay, const std::vector<Label>& labels, const View& view, double pixel) {
    for (const Label& label : labels) {
        if (label.places.empty() || label.text.empty()) continue;
        // The place nearest the eye.
        const Vec3 eye = view.eye;
        const Vec3 at = spaceOf(*std::ranges::min_element(label.places, {}, [&](const Point& place) { return length(spaceOf(place) - eye); }));
        const double depth = dot(at - eye, view.forward);
        if (depth <= 1e-3) continue;
        const Vec3 toEye = normalized(eye - at);
        if (std::ranges::any_of(label.facing, [&](const Point& normal) { return dot(spaceOf(normal), toEye) <= 0.0; })) continue;

        double width = 0.0;
        std::vector<std::pair<Glyph, double>> placed;  // each glyph with where it starts
        for (const char c : label.text) {
            const std::optional<Glyph> glyph = glyphOf(c);
            if (!glyph) continue;
            placed.emplace_back(*glyph, width);
            width += glyph->width + gap;
        }
        if (placed.empty()) continue;
        width -= gap;

        const double unit = textPixels / gridHeight * depth / view.focal * pixel;  // cm
        // The words stand a little nearer the eye than the plate.
        const Vec3 nearer = toEye * (plateBehind * depth / view.focal * pixel);
        const Writing words{.origin = at + nearer - view.right * (width / 2.0 * unit) - view.up * (gridHeight / 2.0 * unit), .right = view.right * unit, .up = view.up * unit};
        Surface plate{.colour = plateColour, .lit = false};
        const Writing back{.origin = words.origin - nearer, .right = words.right, .up = words.up};
        const auto first = static_cast<std::uint32_t>(plate.points.size());
        for (const Vec3 corner : {back.at(-padUnits, -padUnits), back.at(width + padUnits, -padUnits), back.at(width + padUnits, gridHeight + padUnits), back.at(-padUnits, gridHeight + padUnits)})
            plate.points.push_back(pointOf(corner));
        plate.triangles = {first, first + 1, first + 2, first, first + 2, first + 3};
        Surface text{.colour = label.colour, .lit = false};
        for (const auto& [glyph, start] : placed)
            for (const Stroke& stroke : glyph.strokes) addStroke(text, words, stroke, start);
        for (Surface* surface : {&plate, &text}) {
            if (surface->triangles.empty()) continue;
            surface->normals = normalsOf(surface->points, surface->triangles);
            overlay.push_back(std::move(*surface));
        }
    }
}

} // namespace twintailor::render
