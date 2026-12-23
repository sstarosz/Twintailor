#pragma once
// What the 3D view shows, as plain data: lit surfaces of triangles, and lines.
// How it is seen is a View (render/Camera), and what is drawn in front of it,
// as the gizmo is, is a list of surfaces handed over beside it. It knows nothing
// of Vulkan or windows: the Renderer draws it, tests read it, and
// render/Picking finds what is under the mouse in it.
//
//   auto scene = std::make_shared<render::Scene>();
//   scene->surfaces.push_back({.points = ..., .normals = ..., .triangles = ..., .colour = {0.8F, 0.8F, 0.8F}});
//   renderer.draw(scene, camera.view(size));

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "twintailor/core/Ids.h"
#include "twintailor/core/Math.h"

namespace twintailor::render {

struct Colour {
    float red = 0.0F, green = 0.0F, blue = 0.0F, alpha = 1.0F;
};

struct Point {
    float x = 0.0F, y = 0.0F, z = 0.0F;
};

// Geometry that stays as it was made, such as a body's: made once and shared by
// every scene that shows it. The renderer hands it to the graphics card once,
// not with every scene, and keeps it there while anything holds the shape.
//
//   auto shape = std::make_shared<const render::Shape>(render::Shape{.points = ..., .normals = ..., .triangles = ...});
//   scene.surfaces.push_back({.colour = grey, .shape = shape});
struct Shape {
    std::vector<Point> points{};
    std::vector<Point> normals{};            // one per point
    std::vector<std::uint32_t> triangles{};  // three points each
};

// Triangles lit from the light's side and from behind alike: cloth has two sides.
// The front of a surface is the side its triangles run counter-clockwise on.
// One whose colour lets light through (alpha below 1) is drawn after the
// others and the lines, so that what is behind it shows; it hides nothing
// itself. One that is `nearestOnly` besides comes after those, and only its
// side nearest the eye is blended in, once: a closed shape (the body) then
// looks like one sheet of glass, without its far side or its folds showing
// through it.
struct Surface {
    std::vector<Point> points{};
    std::vector<Point> normals{};            // one per point
    std::vector<std::uint32_t> triangles{};  // three points each
    Colour colour{};
    std::optional<PanelId> panel{};          // the panel it shows, for picking; none for the body
    // Of a panel's: how many points it has for each particle of the cloth, a whole layer of points each, so
    // that point k of the layers shows particle k % particles(). Drawn as thick as its fabric, it has a layer
    // on the front of the cloth, one on its back, and those two again lit as facing out across its outline.
    std::uint32_t sides = 1;
    // Of a panel's: its points after the layers. Each stands for a spot between two particles, `share` of the
    // way from the one on a crease to another beside it on the flat panel: there the cloth is drawn round the
    // crease.
    struct Between {
        std::uint32_t from = 0, to = 0;
        float share = 0.0F;
    };
    std::vector<Between> between{};
    bool lit = true;                         // false: drawn in its colour alone, without light and shade (the gizmo)
    std::optional<Colour> back{};            // its colour seen from behind; none: the same as from the front
    std::optional<Colour> wire{};            // the sides of its triangles, drawn over it in this colour
    bool outlined = false;                   // the scene's outline is drawn round what is seen of it
    bool nearestOnly = false;                // of one that lets light through: only its nearest side is blended in
    std::shared_ptr<const Shape> shape{};    // its geometry, in place of the three lists above, which are then empty

    // The geometry that is drawn and picked, wherever it is held.
    const std::vector<Point>& shownPoints() const { return shape ? shape->points : points; }
    const std::vector<Point>& shownNormals() const { return shape ? shape->normals : normals; }
    const std::vector<std::uint32_t>& shownTriangles() const { return shape ? shape->triangles : triangles; }
    // How many particles each layer of a panel's shows.
    std::size_t particles() const { return (points.size() - between.size()) / std::max(sides, 1U); }
};

// Straight lines, blended by their alpha.
struct Lines {
    std::vector<Point> points{};  // two per line
    Colour colour{};
    float width = 1.0F;  // in picture pixels; one where the card draws no wider (Renderer::widestLine)
    float lift = 0.0F;   // drawn this many cm nearer the eye, on the same spot of the picture, so that a surface they lie on does not cut them
    float behind = 0.0F;  // how much of them shows where a panel hides them, of 1; the body hides them whole whatever this says
};

// Where words stand against the place they are for, on the screen.
enum class Beside { Below, Right };

// Words written on the body, such as a tape's length. Where they stand on the screen
// depends on the view, so the scene holds only what is written and where it may be
// (see render/Labels).
struct Label {
    std::vector<Point> places{};  // where it may be written: the one nearest the eye
    std::vector<Point> facing{};  // the surface's normals there; written only while all of them face the eye; none: always
    std::string text{};
    Colour colour{};
    Beside beside = Beside::Below;  // the words stand beside the place, not on it, so that a line through it shows
};

// A dot on the body, such as the end of a tape along the skin: as big on the screen near and far.
struct Marker {
    Point place{};
    std::optional<Point> facing{};  // the surface's normal there; drawn only while it faces the eye; none: always
    Colour colour{};
    double radius = 4.6;  // of the coloured middle, in pixels of the screen
    bool rim = true;      // a pale rim round the middle, which shows on dark and on pale alike
};

// A line round what is seen of the outlined surfaces, over what is beside them: one line round them all, with none
// where they meet.
struct Outline {
    Colour colour{};
    float width = 1.0F;  // in picture pixels
};

struct Scene {
    Colour background{0.094F, 0.106F, 0.133F};
    std::vector<Surface> surfaces;
    std::vector<Lines> lines;
    Outline outline{};
    std::vector<Label> labels;
    std::vector<Marker> markers;
    std::optional<Bounds3> chosen{};  // around what is selected and lit amber, for a view to frame; none: nothing is
};

} // namespace twintailor::render
