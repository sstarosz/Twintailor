#include "twintailor/render/Gizmo.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "Geometry.h"
#include "twintailor/render/Picking.h"
#include "twintailor/render/SceneOf.h"
#include "twintailor/sim/Layout.h"

namespace twintailor::render {

namespace {

using session::GizmoMode;

// Sizes on the screen, in pixels of the screen's own scale (the handles' lengths are in Gizmo.h).
constexpr double linePixels = 1.8;       // half the thickness of a shaft or a ring
constexpr double reachPixels = 9.0;      // how near the mouse must come to a handle to take hold of it
constexpr int roundSides = 12;           // sides of a shaft, a cone or a ring's tube
constexpr int ringSegments = 72;         // pieces of a whole ring
constexpr double smallest = 0.01;        // a scale never goes below a hundredth

constexpr std::array<Vec3, 3> axes{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
// The axes' colours: x red, y green, z blue, as Maya has them; strong, to stand out on cloth and body.
constexpr std::array<Colour, 3> axisColours{{{1.0F, 0.24F, 0.24F}, {0.30F, 0.95F, 0.30F}, {0.25F, 0.52F, 1.0F}}};
constexpr Colour selectedColour{1.0F, 0.75F, 0.27F};
constexpr Colour middleColour{0.97F, 0.97F, 0.97F};
constexpr Colour viewRingColour{0.55F, 0.85F, 1.0F};  // Maya's light blue for the line of sight
constexpr Colour unusedColour{0.52F, 0.53F, 0.56F};   // the scale gizmo's z: there is no thickness to scale
constexpr Colour ballColour{0.75F, 0.76F, 0.80F, 0.12F};  // the rotate gizmo's ball: faint, the panel shows through

constexpr std::array alongHandles{GizmoHandle::AlongX, GizmoHandle::AlongY, GizmoHandle::AlongZ};
constexpr std::array planeHandles{GizmoHandle::PlaneYZ, GizmoHandle::PlaneXZ, GizmoHandle::PlaneXY};  // by the axis they face
constexpr std::array aboutHandles{GizmoHandle::AboutX, GizmoHandle::AboutY, GizmoHandle::AboutZ};

// Which of the three a handle is.
constexpr std::optional<std::size_t> indexIn(const std::array<GizmoHandle, 3>& handles, GizmoHandle handle) {
    const auto found = std::ranges::find(handles, handle);
    if (found == handles.end()) return std::nullopt;
    return static_cast<std::size_t>(found - handles.begin());
}

constexpr Colour dimmed(Colour colour, float by) { return {colour.red * by, colour.green * by, colour.blue * by, colour.alpha}; }

// How the gizmo is seen now: where its centre is drawn and how big a screen pixel is there.
struct Seen {
    PicturePoint centre;
    double perPixel = 1.0;  // cm per pixel of the screen's own scale, at the centre
    double arrow = 0.0;     // cm: how long an arrow is
    Vec3 toEye;        // from the centre to the eye, of unit length
};
std::optional<Seen> seenFrom(const Gizmo& gizmo, const View& view) {
    const std::optional<PicturePoint> centre = pictureOf(view, gizmo.centre);
    if (!centre) return std::nullopt;
    const double depth = std::max(dot(gizmo.centre - view.eye, view.forward), 1.0);
    const double perPixel = depth / view.focal * gizmo.pixel;
    return Seen{*centre, perPixel, gizmoArrowPixels * perPixel, normalized(view.eye - gizmo.centre)};
}

Vec3 ownZ(const Gizmo& gizmo) { return normalized(cross(gizmo.ownX, gizmo.ownY)); }

// The directions of a mode's straight handles: the axes in space, or the panel's own x, y and z.
std::vector<Vec3> directionsOf(const Gizmo& gizmo) {
    if (gizmo.mode == GizmoMode::Scale) return {normalized(gizmo.ownX), normalized(gizmo.ownY), ownZ(gizmo)};
    if (gizmo.mode == GizmoMode::Move) return {axes[0], axes[1], axes[2]};
    return {};
}

// Where a straight handle ends in the picture; empty when it points so nearly
// at the eye that it is too short to show or take hold of.
std::optional<PicturePoint> tipOf(const Gizmo& gizmo, const Seen& seen, const View& view, Vec3 direction) {
    const std::optional<PicturePoint> tip = pictureOf(view, gizmo.centre + direction * seen.arrow);
    if (!tip || length(*tip - seen.centre) <= 2.0 * reachPixels * gizmo.pixel) return std::nullopt;
    return tip;
}

// A square handle between two axes a and b, coloured as the axis it faces, as in Maya.
struct Plane {
    GizmoHandle handle;
    Vec3 a, b;
    Colour colour;
};
// Move: one between each two axes in space; Scale: one between the panel's own x and y.
std::vector<Plane> planesOf(const Gizmo& gizmo) {
    if (gizmo.mode == GizmoMode::Move) {
        std::vector<Plane> planes;
        planes.reserve(3);
        for (int facing = 0; facing < 3; ++facing)
            planes.push_back({planeHandles[facing], axes[(facing + 1) % 3], axes[(facing + 2) % 3], dimmed(axisColours[facing], 0.85F)});
        return planes;
    }
    if (gizmo.mode == GizmoMode::Scale)
        return {{GizmoHandle::PlaneXY, normalized(gizmo.ownX), normalized(gizmo.ownY), dimmed(axisColours[2], 0.85F)}};
    return {};
}
// The square's corners in order.
constexpr std::array<Vec3, 4> planeCorners(const Gizmo& gizmo, const Seen& seen, const Plane& plane) {
    const Vec3 a = plane.a, b = plane.b;
    const Vec3 middle = gizmo.centre + (a + b) * (seen.arrow * 0.3);
    const double half = seen.arrow * 0.09;
    return {middle - a * half - b * half, middle + a * half - b * half, middle + a * half + b * half, middle - a * half + b * half};
}
// A plane seen nearly edge on (within about 20 degrees) is too thin to show, and would lie over the arrows.
bool planeShown(const Seen& seen, const Plane& plane) { return std::abs(dot(cross(plane.a, plane.b), seen.toEye)) > 0.35; }

// The points of a ring about `axis`. A ring about an axis shows, as Maya's
// do, only what is in front of the centre or a little behind it: seen edge on
// a little more than its front half, facing the eye the whole of it. The
// ring about the line of sight is always whole.
struct Ring {
    std::vector<Vec3> points;
    bool closed = false;
};
constexpr double behind = 0.25;  // how far behind the centre a ring still shows, as a part of its radius
Ring ringOf(const Gizmo& gizmo, const Seen& seen, Vec3 axis, double radius, bool frontOnly) {
    // u points from the centre towards the eye, within the ring's plane: what shows is either side of it.
    Vec3 u = seen.toEye - axis * dot(seen.toEye, axis);
    const double lean = length(u);  // 0: the ring faces the eye; 1: it is seen edge on
    if (lean < 1e-6) u = cross(axis, std::abs(axis.y) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0});
    u = normalized(u);
    const Vec3 v = cross(axis, u);
    Ring ring;
    ring.closed = !frontOnly || lean <= behind;
    // A point at angle a from u is cos(a) · lean · radius in front of the centre.
    const double reach = ring.closed ? pi : std::acos(-behind / lean);
    const int pieces = std::max(8, static_cast<int>(std::ceil(ringSegments * reach / pi)));
    for (int i = 0; i < pieces + (ring.closed ? 0 : 1); ++i) {
        const double angle = -reach + 2.0 * reach * i / pieces;
        ring.points.push_back(gizmo.centre + (u * std::cos(angle) + v * std::sin(angle)) * radius);
    }
    return ring;
}

// How near a place in the picture comes to a ring as drawn, in picture pixels.
double distanceToRing(const Ring& ring, const View& view, PicturePoint at) {
    double best = 1e300;
    std::optional<PicturePoint> previous, first;
    for (const Vec3& point : ring.points) {
        const std::optional<PicturePoint> drawn = pictureOf(view, point);
        if (!drawn) {
            previous.reset();
            continue;
        }
        if (!first) first = drawn;
        if (previous) best = std::min(best, distanceToSegment(at, *previous, *drawn));
        previous = drawn;
    }
    if (ring.closed && previous && first) best = std::min(best, distanceToSegment(at, *previous, *first));
    return best;
}

// Whether a place is inside a closed ring as drawn: on the disc it goes round.
bool insideRing(const Ring& ring, const View& view, PicturePoint at) {
    std::vector<PicturePoint> drawn;
    drawn.reserve(ring.points.size());
    for (const Vec3& point : ring.points) {
        const std::optional<PicturePoint> there = pictureOf(view, point);
        if (!there) return false;
        drawn.push_back(*there);
    }
    return insideConvex(at, drawn);
}

// Where along the line `from + axis * t` the ray passes closest; empty when they run (almost) together.
std::optional<double> along(Vec3 from, Vec3 axis, const Ray& ray) {
    const double b = dot(axis, ray.direction), across = 1.0 - b * b;
    if (across < 1e-3) return std::nullopt;
    const Vec3 between = from - ray.from;
    return std::clamp((b * dot(ray.direction, between) - dot(axis, between)) / across, -5000.0, 5000.0);
}

// The angle of a place about the centre as the screen shows it: counter-clockwise, in degrees.
double screenAngle(PicturePoint at, PicturePoint centre) { return degrees(angleOf({at.x - centre.x, centre.y - at.y})); }
double withinHalfTurn(double degrees) { return std::remainder(degrees, 360.0); }
double snapped(double value, double step) { return step > 0.0 ? std::round(value / step) * step : value; }

// ---- Drawing ----

// A round solid along `axis` from `start`: radius `from` at the start, `to` at the end, `length` long, closed at both ends.
void addRound(Surface& into, Vec3 start, Vec3 axis, double length, double from, double to) {
    const Vec3 u = normalized(cross(axis, std::abs(axis.y) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0}));
    const Vec3 v = cross(axis, u);
    const auto first = static_cast<std::uint32_t>(into.points.size());
    const Vec3 end = start + axis * length;
    for (int side = 0; side < roundSides; ++side) {
        const double angle = 2.0 * pi * side / roundSides;
        const Vec3 out = u * std::cos(angle) + v * std::sin(angle);
        into.points.push_back(pointOf(start + out * from));
        into.points.push_back(pointOf(end + out * to));
    }
    const auto startMiddle = static_cast<std::uint32_t>(into.points.size());
    into.points.push_back(pointOf(start));
    into.points.push_back(pointOf(end));
    for (std::uint32_t side = 0; side < roundSides; ++side) {
        const std::uint32_t next = (side + 1) % roundSides;
        const std::uint32_t a0 = first + 2 * side, a1 = a0 + 1, b0 = first + 2 * next, b1 = b0 + 1;
        into.triangles.insert(into.triangles.end(), {a0, b0, b1, a0, b1, a1, startMiddle, b0, a0, startMiddle + 1, a1, b1});
    }
}

// A thin tube along a ring's points.
void addTube(Surface& into, const Ring& ring, double radius) {
    const std::size_t count = ring.points.size();
    for (std::size_t i = 0; i + 1 < count + (ring.closed ? 1 : 0); ++i) {
        const Vec3 a = ring.points[i], b = ring.points[(i + 1) % count];
        const double piece = length(b - a);
        if (piece > 1e-9) addRound(into, a, (b - a) * (1.0 / piece), piece, radius, radius);
    }
}

// A box about `centre`, `half` out along each of three directions.
void addBox(Surface& into, Vec3 centre, Vec3 a, Vec3 b, Vec3 c, double half) {
    const auto first = static_cast<std::uint32_t>(into.points.size());
    for (int corner = 0; corner < 8; ++corner)
        into.points.push_back(pointOf(centre + a * (corner & 1 ? half : -half) + b * (corner & 2 ? half : -half) + c * (corner & 4 ? half : -half)));
    // Two triangles for each face, the corners numbered by their bits a, b, c.
    constexpr std::array<std::array<std::uint32_t, 4>, 6> faces{
        {{0, 2, 3, 1}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 6, 7, 3}, {0, 4, 6, 2}, {1, 3, 7, 5}}};
    for (const auto& f : faces) into.triangles.insert(into.triangles.end(), {first + f[0], first + f[1], first + f[2], first + f[0], first + f[2], first + f[3]});
}

void addQuad(Surface& into, const std::array<Vec3, 4>& corners) {
    const auto first = static_cast<std::uint32_t>(into.points.size());
    for (const Vec3& corner : corners) into.points.push_back(pointOf(corner));
    into.triangles.insert(into.triangles.end(), {first, first + 1, first + 2, first, first + 2, first + 3});
}

void put(std::vector<Surface>& overlay, Surface surface) {
    if (surface.triangles.empty()) return;
    surface.normals = normalsOf(surface.points, surface.triangles);
    overlay.push_back(std::move(surface));
}

} // namespace

std::optional<Gizmo> gizmoOf(const session::Session& session, PanelId panel) {
    if (!session.mesh() || !session.document().contains(panel)) return std::nullopt;
    const sim::PanelMesh* mesh = session.mesh()->find(panel);
    const sim::PanelMesh* shown = session.shownMesh().find(panel);
    if (!mesh || !shown || shown->triangles.empty()) return std::nullopt;
    const Arrangement place = sim::arrangementOf(session.document(), *mesh);
    Vec3 centre = place.at;
    // Cloth hangs away from where it is arranged: then the gizmo stands on it,
    // at the particle that is nearest the anchor in the flat pattern.
    if (session.clothShown()) {
        const auto p = static_cast<std::size_t>(shown - session.shownMesh().panels.data());
        const sim::Placement& positions = session.shownPositions();
        if (p < positions.size() && positions[p].size() == shown->points.size()) {
            const auto nearest = std::ranges::min_element(shown->points, {}, [&](Vec2 point) { return dot(point - shown->anchor, point - shown->anchor); });
            centre = positions[p][static_cast<std::size_t>(nearest - shown->points.begin())];
        }
    }
    return Gizmo{.centre = centre, .ownX = sim::inSpace(place, {1.0, 0.0, 0.0}), .ownY = sim::inSpace(place, {0.0, 1.0, 0.0})};
}

std::optional<GizmoHandle> handleAt(const Gizmo& gizmo, const View& view, PicturePoint at) {
    const std::optional<Seen> seen = seenFrom(gizmo, view);
    if (!seen) return std::nullopt;
    const double reach = reachPixels * gizmo.pixel;
    if (gizmo.mode == GizmoMode::Rotate) {
        std::optional<GizmoHandle> nearest;
        double best = reach;
        for (std::size_t i = 0; i < 3; ++i)
            if (const double d = distanceToRing(ringOf(gizmo, *seen, axes[i], gizmoRingPixels * seen->perPixel, true), view, at); d <= best) {
                best = d;
                nearest = aboutHandles[i];
            }
        if (nearest) return nearest;
        // The outer ring and the ball as they are drawn: away from the middle of the picture they are not round.
        const Ring outer = ringOf(gizmo, *seen, seen->toEye, gizmoViewRingPixels * seen->perPixel, false);
        if (distanceToRing(outer, view, at) <= reach) return GizmoHandle::AboutView;
        const Ring ball = ringOf(gizmo, *seen, seen->toEye, gizmoRingPixels * seen->perPixel, false);
        if (insideRing(ball, view, at)) return GizmoHandle::Free;  // between the rings
        return std::nullopt;
    }
    if (std::abs(at.x - seen->centre.x) <= reach && std::abs(at.y - seen->centre.y) <= reach) return GizmoHandle::Middle;
    // A plane's square first: inside it is the plane, even where an arrow passes near.
    for (const Plane& plane : planesOf(gizmo)) {
        if (!planeShown(*seen, plane)) continue;
        std::array<PicturePoint, 4> quad;
        bool drawn = true;
        const std::array<Vec3, 4> corners = planeCorners(gizmo, *seen, plane);
        for (std::size_t c = 0; c < 4; ++c)
            if (const std::optional<PicturePoint> p = pictureOf(view, corners[c])) quad[c] = *p;
            else drawn = false;
        if (drawn && insideConvex(at, quad)) return plane.handle;
    }
    std::optional<GizmoHandle> nearest;
    double best = reach;
    const std::vector<Vec3> directions = directionsOf(gizmo);
    for (std::size_t i = 0; i < directions.size(); ++i)
        if (const std::optional<PicturePoint> tip = tipOf(gizmo, *seen, view, directions[i]))
            if (const double d = distanceToSegment(at, seen->centre, *tip); d <= best) {
                best = d;
                nearest = alongHandles[i];
            }
    return nearest;
}

std::optional<Vec3> moveBy(const Gizmo& gizmo, GizmoHandle handle, const View& view, PicturePoint pressed, PicturePoint now, double step) {
    if (gizmo.mode != GizmoMode::Move) return std::nullopt;
    const auto rounded = [step](Vec3 by) { return Vec3{snapped(by.x, step), snapped(by.y, step), snapped(by.z, step)}; };
    const Ray from = rayThrough(view, pressed), to = rayThrough(view, now);
    if (const std::optional<std::size_t> axis = indexIn(alongHandles, handle)) {
        const std::optional<double> start = along(gizmo.centre, axes[*axis], from), end = along(gizmo.centre, axes[*axis], to);
        if (!start || !end) return std::nullopt;
        return axes[*axis] * snapped(*end - *start, step);
    }
    if (const std::optional<std::size_t> facing = indexIn(planeHandles, handle)) {
        const std::optional<Vec3> start = onPlane(from, gizmo.centre, axes[*facing]), end = onPlane(to, gizmo.centre, axes[*facing]);
        if (!start || !end) return std::nullopt;
        Vec3 by = *end - *start;
        by = by - axes[*facing] * dot(by, axes[*facing]);  // exactly in the plane
        return rounded(by);
    }
    if (handle != GizmoHandle::Middle) return std::nullopt;
    // Across the view: in the plane through the centre that faces the camera.
    const std::optional<Vec3> by = acrossTheView(view, gizmo.centre, pressed, now);
    if (!by) return std::nullopt;
    return rounded(*by);
}

std::optional<Turn> turnBy(const Gizmo& gizmo, GizmoHandle handle, const View& view, PicturePoint pressed, PicturePoint now, double step) {
    if (gizmo.mode != GizmoMode::Rotate) return std::nullopt;
    const std::optional<Seen> seen = seenFrom(gizmo, view);
    if (!seen) return std::nullopt;
    const double swept = withinHalfTurn(screenAngle(now, seen->centre) - screenAngle(pressed, seen->centre));
    if (handle == GizmoHandle::AboutView) return Turn{seen->toEye, snapped(swept, step)};
    if (handle == GizmoHandle::Free) {
        // The ball: the drag, as a direction in space, turns the front of the
        // ball along with it, about the line in the screen square to it.
        const Axes screen = axesAlong(seen->toEye * -1.0);
        const Vec2 dragged = (now - pressed) * (1.0 / gizmo.pixel);
        const double pixels = length(dragged);
        if (pixels < 1e-9) return Turn{screen.up, 0.0};
        const Vec3 drag = screen.right * dragged.x - screen.up * dragged.y;  // the picture's y runs down
        return Turn{normalized(cross(seen->toEye, drag)), snapped(degrees(pixels / gizmoRingPixels), step)};
    }
    const std::optional<std::size_t> axis = indexIn(aboutHandles, handle);
    if (!axis) return std::nullopt;
    const double facing = dot(axes[*axis], seen->toEye);
    // Seen face on, the ring turns with the mouse going round the centre.
    if (std::abs(facing) > 0.5) return Turn{axes[*axis], snapped(facing > 0.0 ? swept : -swept, step)};
    // Seen aslant, by how far the mouse moves along the ring where it was taken hold of.
    const Ring ring = ringOf(gizmo, *seen, axes[*axis], gizmoRingPixels * seen->perPixel, true);
    const Vec3 held = *std::ranges::min_element(ring.points, {}, [&](Vec3 point) {
        const std::optional<PicturePoint> drawn = pictureOf(view, point);
        return drawn ? length(*drawn - pressed) : std::numeric_limits<double>::infinity();
    });
    const Vec3 tangent = normalized(cross(axes[*axis], held - gizmo.centre));
    const std::optional<PicturePoint> a = pictureOf(view, held), b = pictureOf(view, held + tangent * (seen->arrow * 0.1));
    if (!a || !b) return std::nullopt;
    const Vec2 along = *b - *a;
    if (length(along) < 1e-6) return std::nullopt;
    const double pixels = dot(now - pressed, along) / length(along);
    return Turn{axes[*axis], snapped(degrees(pixels / (gizmoRingPixels * gizmo.pixel)), step)};
}

std::optional<session::Factors> scaleBy(const Gizmo& gizmo, GizmoHandle handle, const View& view, PicturePoint pressed, PicturePoint now,
                                        double step) {
    if (gizmo.mode != GizmoMode::Scale) return std::nullopt;
    const auto rounded = [step](double factor) { return std::max(snapped(std::max(factor, smallest), step), smallest); };
    if (handle == GizmoHandle::Middle) {
        const double even = rounded(1.0 + (now.x - pressed.x) / gizmo.pixel / 100.0);
        return session::Factors{even, even};
    }
    if (handle != GizmoHandle::AlongX && handle != GizmoHandle::AlongY && handle != GizmoHandle::PlaneXY) return std::nullopt;
    const std::optional<Seen> seen = seenFrom(gizmo, view);
    if (!seen) return std::nullopt;
    // The square between x and y scales both, by how far along the line between them the mouse goes.
    const Vec3 direction = normalized(handle == GizmoHandle::AlongX   ? gizmo.ownX
                                           : handle == GizmoHandle::AlongY ? gizmo.ownY
                                                                            : normalized(gizmo.ownX) + normalized(gizmo.ownY));
    const std::optional<double> start = along(gizmo.centre, direction, rayThrough(view, pressed));
    const std::optional<double> end = along(gizmo.centre, direction, rayThrough(view, now));
    if (!start || !end) return std::nullopt;
    // Taken hold of right at the middle, the handle's own length stands in for the distance.
    const double held = std::abs(*start) > seen->arrow * 0.1 ? *start : seen->arrow;
    const double factor = rounded(1.0 + (*end - *start) / held);
    if (handle == GizmoHandle::PlaneXY) return session::Factors{factor, factor};
    return handle == GizmoHandle::AlongX ? session::Factors{factor, 1.0} : session::Factors{1.0, factor};
}

void addGizmo(std::vector<Surface>& overlay, const Gizmo& gizmo, const View& view, std::optional<GizmoHandle> lit) {
    const std::optional<Seen> seen = seenFrom(gizmo, view);
    if (!seen) return;
    const double arrow = seen->arrow, line = linePixels * seen->perPixel;
    const auto colourOf = [&](GizmoHandle handle, Colour own) { return lit == handle ? selectedColour : own; };

    if (gizmo.mode == GizmoMode::Rotate) {
        for (std::size_t i = 0; i < 3; ++i) {
            Surface ring{.colour = colourOf(aboutHandles[i], axisColours[i]), .lit = false};
            addTube(ring, ringOf(gizmo, *seen, axes[i], gizmoRingPixels * seen->perPixel, true), line * 1.2);
            put(overlay, std::move(ring));
        }
        Surface outer{.colour = colourOf(GizmoHandle::AboutView, viewRingColour), .lit = false};
        addTube(outer, ringOf(gizmo, *seen, seen->toEye, gizmoViewRingPixels * seen->perPixel, false), line);
        put(overlay, std::move(outer));
        // The ball between the rings: a faint disc facing the eye, drawn last so
        // that the parts of the rings just behind it show through it.
        const auto [right, up] = axesAlong(seen->toEye * -1.0);
        Surface ball{.colour = lit == GizmoHandle::Free ? Colour{selectedColour.red, selectedColour.green, selectedColour.blue, 0.22F} : ballColour,
                     .lit = false};
        const double radius = gizmoRingPixels * seen->perPixel;
        ball.points.push_back(pointOf(gizmo.centre));
        for (int i = 0; i < ringSegments; ++i) {
            const double angle = 2.0 * pi * i / ringSegments;
            ball.points.push_back(pointOf(gizmo.centre + (right * std::cos(angle) + up * std::sin(angle)) * radius));
            const auto at = static_cast<std::uint32_t>(i + 1), next = static_cast<std::uint32_t>((i + 1) % ringSegments + 1);
            ball.triangles.insert(ball.triangles.end(), {0, at, next});
        }
        put(overlay, std::move(ball));
        return;
    }

    const std::vector<Vec3> directions = directionsOf(gizmo);
    const double middleHalf = arrow * 0.07;
    for (std::size_t i = 0; i < directions.size(); ++i) {
        if (!tipOf(gizmo, *seen, view, directions[i])) continue;
        const Vec3 d = directions[i];
        const bool unused = gizmo.mode == GizmoMode::Scale && i == 2;  // the panel's own z: it has no thickness to scale
        Surface handle{.colour = unused ? unusedColour : colourOf(alongHandles[i], axisColours[i]), .lit = false};
        if (gizmo.mode == GizmoMode::Move) {
            // A thin shaft and a cone at its tip.
            const double shaft = arrow * 0.78;
            addRound(handle, gizmo.centre + d * middleHalf, d, shaft - middleHalf, line, line);
            addRound(handle, gizmo.centre + d * shaft, d, arrow - shaft, arrow * 0.065, 0.0);
        } else {
            // A thin shaft and a cube at its end, square to the panel.
            const double cube = arrow * 0.06;
            const Vec3 other = normalized(i == 0 ? gizmo.ownY : gizmo.ownX), out = normalized(cross(d, other));
            addRound(handle, gizmo.centre + d * middleHalf, d, arrow - cube - middleHalf, line, line);
            addBox(handle, gizmo.centre + d * (arrow - cube), d, other, out, cube);
        }
        put(overlay, std::move(handle));
    }
    for (const Plane& plane : planesOf(gizmo)) {
        if (!planeShown(*seen, plane)) continue;
        Surface square{.colour = colourOf(plane.handle, plane.colour), .lit = false};
        addQuad(square, planeCorners(gizmo, *seen, plane));
        put(overlay, std::move(square));
    }
    if (gizmo.mode == GizmoMode::Move) {
        // The middle: a square facing the screen.
        const auto [right, up] = axesAlong(seen->toEye * -1.0);
        const double half = arrow * 0.06;
        Surface middle{.colour = colourOf(GizmoHandle::Middle, middleColour), .lit = false};
        addQuad(middle, {gizmo.centre - right * half - up * half, gizmo.centre + right * half - up * half, gizmo.centre + right * half + up * half,
                         gizmo.centre - right * half + up * half});
        put(overlay, std::move(middle));
    } else {
        Surface middle{.colour = colourOf(GizmoHandle::Middle, middleColour), .lit = false};
        addBox(middle, gizmo.centre, normalized(gizmo.ownX), normalized(gizmo.ownY), ownZ(gizmo), middleHalf);
        put(overlay, std::move(middle));
    }
}

void addCornerAxes(std::vector<Surface>& overlay, const View& view, double pixel) {
    // A spot a little in from the bottom left corner, as deep as what the
    // camera turns about, and arrows as long there as `cornerPixels` on the screen.
    constexpr double cornerPixels = 26.0, inset = 40.0;
    const Ray ray = rayThrough(view, {inset * pixel, view.size.height - inset * pixel});
    const double depth = view.distance / std::max(dot(ray.direction, view.forward), 1e-3);
    const Vec3 at = ray.from + ray.direction * depth;
    const double arrow = cornerPixels * pixel * view.distance / view.focal;
    for (std::size_t i = 0; i < 3; ++i) {
        Surface surface{.colour = axisColours[i], .lit = false};
        addRound(surface, at, axes[i], arrow * 0.72, arrow * 0.04, arrow * 0.04);
        addRound(surface, at + axes[i] * (arrow * 0.72), axes[i], arrow * 0.28, arrow * 0.11, 0.0);
        put(overlay, std::move(surface));
    }
}

} // namespace twintailor::render
