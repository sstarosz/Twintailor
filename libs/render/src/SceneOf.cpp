#include "twintailor/render/SceneOf.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <numbers>
#include <optional>
#include <ranges>
#include <span>

#include "Geometry.h"
#include "twintailor/core/Avatar.h"
#include "twintailor/core/Document.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"
#include "twintailor/core/Find.h"
#include "twintailor/core/Units.h"
#include "twintailor/session/Session.h"
#include "twintailor/cloth/SimulationWorld.h"
#include "twintailor/sim/Measure.h"
#include "twintailor/sim/Mesh.h"
#include "twintailor/sim/Normals.h"

namespace twintailor::render {

namespace {

// The meaning of colours, as on the table.
constexpr Colour bodyColour{0.55F, 0.56F, 0.6F};
constexpr Colour selectedColour{1.0F, 0.75F, 0.27F};
constexpr Colour instanceColour{0.75F, 0.62F, 0.95F};
// The table's seam blue, deeper: it is seen against pale cloth, not the dark table.
constexpr Colour seamColour{0.18F, 0.46F, 0.98F};
constexpr Colour openColour{0.92F, 0.22F, 0.18F};  // the window's error red, deeper in the same way
// The second side of a seam being sewn: the table's green for it, deeper; and its threads, pale on the cloth and
// the dark background alike.
constexpr Colour secondSideColour{0.14F, 0.68F, 0.36F};
constexpr Colour sewingThreadColour{1.0F, 0.89F, 0.59F};
constexpr int sewingThreads = 16;  // pieces between the threads of a seam being sewn: few enough that a cross reads

constexpr float seamWidth = 2.0F, selectedSeamWidth = 4.0F;  // a seam's edges, in pixels of the screen's own scale
constexpr Colour tapeColour{0.16F, 0.86F, 0.72F};
constexpr Colour tapeTextColour{1.0F, 1.0F, 1.0F};
constexpr float tapeWidth = 3.5F, litTapeWidth = 5.5F;
constexpr float tapeUnderCloth = 0.35F;               // how much of a tape shows through the cloth over it
constexpr Colour hipLineColour{0.22F, 0.77F, 0.73F};  // the table's teal of a line a formula drives
constexpr float hipLineWidth = 2.5F;
constexpr Colour drawnLineColour{0.36F, 0.38F,
                                 0.43F};  // the table's grey of a line drawn in a panel, deeper: it is seen against pale cloth
constexpr float drawnLineWidth = 2.0F;
constexpr float threadWidth = 1.0F;                    // the lines from each particle to the one it is sewn to: thin, so a cross reads
constexpr float threadAlpha = 0.75F;                   // many lie close together: a little of what is behind shows
constexpr float seamLift = 0.5F;                       // cm
constexpr Colour clothSpotColour{0.1F, 0.25F, 0.95F};  // the spot of the cloth pressed last: the same deep blue as the table's dot of it
constexpr double clothSpotRadius = 6.6;                // its dot's, in pixels, with no rim: the table's is as big
constexpr float inactiveAlpha = 0.3F;                  // a deactivated panel is seen through
// A panel that is frozen, selected or both, whatever its fabric: bright, as the light on the cloth darkens them.
constexpr Colour frozenColour{0.72F, 0.89F, 1.0F};  // as on the table
constexpr Colour selectedPanelColour{1.0F, 0.83F, 0.3F};
constexpr Colour selectedFrozenColour{1.0F, 0.95F, 0.68F};
constexpr float seeThroughBodyAlpha = 0.35F;
constexpr Colour bodyWireColour{0.05F, 0.06F, 0.08F, 0.6F};

double length3(Point a,
               Point b) {
    return length(Vec3{b.x - a.x, b.y - a.y, b.z - a.z});
}

Point normalOf(Vec3 sum) { return pointOf(length(sum) > 0.0 ? normalized(sum) : Vec3{0.0, 1.0, 0.0}); }

// Places in space as the card takes them.
std::vector<Point> pointsOf(std::span<const Vec3> places) {
    std::vector<Point> points;
    points.reserve(places.size());
    for (const Vec3& place : places) {
        points.push_back(pointOf(place));
    }
    return points;
}

constexpr Colour colourOf(FabricColour fabric) {
    return {static_cast<float>(fabric.red) / 255.0F, static_cast<float>(fabric.green) / 255.0F, static_cast<float>(fabric.blue) / 255.0F};
}

// A panel's back: its colour, darker and cooler, so that which way it faces
// shows at a glance and what it is (its fabric, an instance) still does.
constexpr Colour behind(Colour front) { return {front.red * 0.58F, front.green * 0.61F, front.blue * 0.77F, front.alpha}; }

// The cloth last seen; one with no panels while there is none.
const cloth::ClothSnapshot& clothOf(const session::Session& session) {
    static const cloth::ClothSnapshot none{.restShape = std::make_shared<const cloth::ClothRestShape>(), .motion = {}};
    return session.cloth() ? *session.cloth() : none;
}

// A panel of the cloth last seen and where its particles are. No mesh: the cloth has no such panel.
struct ShownPanel {
    const PanelMesh* mesh = nullptr;
    std::span<const Vec3> positions;  // as many as the mesh has points
};
ShownPanel shownPanel(const session::Session& session,
                      PanelId id) {
    const cloth::ClothSnapshot& cloth = clothOf(session);
    const cloth::PanelRestShape* const panel = cloth.restShape->find(id);
    if (!panel) {
        return {};
    }
    return {panel->mesh.get(), cloth.motion.panels[static_cast<std::size_t>(panel - cloth.restShape->panels.data())].positions};
}

// The particles along a shown panel's edge, where the cloth has them now, with how far along the edge each lies,
// flat, as a share of the edge. Empty when the panel is hidden or the cloth has no such edge.
struct AlongEdge {
    std::vector<Vec3> places;
    std::vector<double> shares;
};
AlongEdge alongEdge(const session::Session& session,
                    const PanelEdge& edge) {
    const auto [panel, placed] = shownPanel(session, edge.panel);
    if (!panel || !session.panelShown(edge.panel)) {
        return {};
    }
    const EdgeParticles* along = panel->along(edge.edge);
    if (!along || along->points.empty()) {
        return {};
    }
    AlongEdge found{.places = {placed[along->points.front()]}, .shares = {0.0}};
    for (std::size_t k = 1; k < along->points.size(); ++k) {
        found.places.push_back(placed[along->points[k]]);
        found.shares.push_back(found.shares.back() + length(panel->points[along->points[k]] - panel->points[along->points[k - 1]]));
    }
    const double total = std::max(found.shares.back(), 1e-12);
    for (double& share : found.shares) {
        share /= total;
    }
    return found;
}

// A box grown to take a point in, made by the first.
constexpr void include(std::optional<Bounds3>& box,
                       Vec3 point) {
    if (box) {
        box->include(point);
    } else {
        box = Bounds3{point, point};
    }
}

// The lines along sewn parts of edges, where the cloth has them.
Lines edgeLinesOf(const session::Session& session,
                  std::span<const SewnPart> parts,
                  Colour colour,
                  float width) {
    Lines edges{.points = {}, .colour = colour, .width = width, .lift = seamLift};
    for (const SewnPart& part : parts) {
        const AlongEdge along = alongEdge(session, part.edge);
        const double low = std::min(part.from, part.to) - 1e-6;
        const double high = std::max(part.from, part.to) + 1e-6;
        for (std::size_t k = 1; k < along.places.size(); ++k) {
            if (along.shares[k - 1] >= low && along.shares[k] <= high) {
                edges.points.insert(edges.points.end(), {pointOf(along.places[k - 1]), pointOf(along.places[k])});
            }
        }
    }
    return edges;
}

// Where a share of a side's whole length is, between the particles of the part it falls on.
std::optional<Vec3> placeOnSide(const session::Session& session,
                                std::span<const SewnPart> parts,
                                double share) {
    double total = 0.0;
    for (const SewnPart& part : parts) {
        total += part.length;
    }
    double left = share * total;
    for (std::size_t p = 0; p < parts.size(); ++p) {
        const SewnPart& part = parts[p];
        if (left > part.length + 1e-9 && p + 1 < parts.size()) {
            left -= part.length;
            continue;
        }
        const double onPart = part.length > 0.0 ? std::clamp(left / part.length, 0.0, 1.0) : 0.0;
        const double at = part.from + (part.to - part.from) * onPart;
        const AlongEdge along = alongEdge(session, part.edge);
        if (along.places.empty()) {
            return std::nullopt;
        }
        for (std::size_t k = 1; k < along.places.size(); ++k) {
            if (at <= along.shares[k] || k + 1 == along.places.size()) {
                const double span = along.shares[k] - along.shares[k - 1];
                const double t = span > 0.0 ? std::clamp((at - along.shares[k - 1]) / span, 0.0, 1.0) : 0.0;
                return along.places[k - 1] + (along.places[k] - along.places[k - 1]) * t;
            }
        }
        return along.places.front();
    }
    return std::nullopt;
}

// The seam being sewn on the table (SceneOptions::sewing), on the cloth as it is now: its first side's edges in
// blue, its second's in green, and threads from places on the one to where they will meet the other, at even
// shares of each side's length. A twisted seam's threads cross. Drawn last, to lie on top.
void addSewing(Scene& scene,
               const session::Session& session,
               const Seam& seam,
               float pixel) {
    const Result& shapes = session.editor().shapes();
    const auto partsOfSide = [&](const std::vector<SeamStretch>& side) {
        std::vector<SewnPart> parts;
        for (const SeamStretch& stretch : side) {
            if (const PanelResult* panel = findBy(shapes.panels, stretch.panel, &PanelResult::panel)) {
                const std::vector<SewnPart> here = partsOf(panel->pattern, stretch);
                parts.insert(parts.end(), here.begin(), here.end());
            }
        }
        return parts;
    };
    const std::vector<SewnPart> a = partsOfSide(seam.a);
    const std::vector<SewnPart> b = partsOfSide(seam.b);
    Lines threads{.points = {}, .colour = sewingThreadColour, .width = threadWidth * pixel, .lift = seamLift};
    if (!a.empty() && !b.empty()) {
        for (int k = 0; k <= sewingThreads; ++k) {
            const double share = static_cast<double>(k) / sewingThreads;
            const std::optional<Vec3> from = placeOnSide(session, a, share);
            const std::optional<Vec3> to = placeOnSide(session, b, share);
            if (from && to) {
                threads.points.insert(threads.points.end(), {pointOf(*from), pointOf(*to)});
            }
        }
    }
    std::array<Lines, 3> made{edgeLinesOf(session, a, seamColour, selectedSeamWidth * pixel),
                              edgeLinesOf(session, b, secondSideColour, selectedSeamWidth * pixel), std::move(threads)};
    for (Lines& lines : made) {
        if (!lines.points.empty()) {
            scene.lines.push_back(std::move(lines));
        }
    }
}

// The lines of every seam there is something to see of: one along both its sewn
// edges, and one from each particle to the particle it is sewn to, which shows
// which end meets which (a twisted seam's lines cross). A closed seam has none,
// so that the cloth is seen as it will be, unless it is the selected one, which
// is in amber and comes last, to lie on top. One that waits, because both its
// sides are held or frozen, is lined in red. A hidden seam has no lines, and a hidden panel's side of a seam
// is left out with the lines to it. A seam that is off holds nothing: it is
// lined only while selected, along its edges, in amber.
void addSeams(Scene& scene,
              const session::Session& session,
              const SceneOptions& options) {
    const Document& doc = session.document();
    const cloth::ClothSnapshot& cloth = clothOf(session);
    const std::vector<cloth::PanelRestShape>& panels = cloth.restShape->panels;
    const std::vector<cloth::PanelMotion>& states = cloth.motion.panels;
    const auto pixel = static_cast<float>(options.pixel);
    const auto placed = [&](std::size_t panel, std::uint32_t point) {
        return panel < states.size() && panel < panels.size() && states[panel].positions.size() == panels[panel].mesh->points.size() &&
               point < states[panel].positions.size();
    };
    // The lines along the sewn parts of the edges, where the cloth has them.
    const auto edgesOf = [&](SeamId seam, Colour colour, float width) {
        Lines edges{.points = {}, .colour = colour, .width = width * pixel, .lift = seamLift};
        const SeamResult* sewn = findBy(session.editor().shapes().seams, seam, &SeamResult::seam);
        if (!sewn) {
            return edges;
        }
        for (const std::vector<SewnPart>* side : {&sewn->partsA, &sewn->partsB}) {
            Lines more = edgeLinesOf(session, *side, colour, width * pixel);
            edges.points.insert(edges.points.end(), more.points.begin(), more.points.end());
        }
        return edges;
    };
    const std::vector<cloth::WaitingSeam> waiting = cloth::waitingSeams(cloth);
    std::vector<Lines> selected;
    // A seam's stitches follow each other.
    const auto ofOneSeam = [](const Stitch& a, const Stitch& b) { return a.seam == b.seam; };
    for (const auto& stitches : cloth.restShape->stitches | std::views::chunk_by(ofOneSeam)) {
        const SeamId id = stitches.front().seam;
        // A mesh a few frames old may name a seam that is gone, or off by now.
        if (!doc.contains(id) || !doc.get(id).on || !session.seamShown(id)) {
            continue;
        }
        const bool chosen = std::ranges::contains(options.seams, id);
        const bool leftOpen = std::ranges::contains(waiting, id, &cloth::WaitingSeam::seam);
        const Colour colour = chosen ? selectedColour : leftOpen ? openColour : seamColour;
        Lines threads{.points = {}, .colour = colour, .width = threadWidth * pixel, .lift = seamLift};
        if (!chosen) {
            threads.colour.alpha = threadAlpha;
        }
        bool closed = true;
        for (const Stitch& stitch : stitches) {
            if (!placed(stitch.panelA, stitch.pointA) || !placed(stitch.panelB, stitch.pointB)) {
                continue;
            }
            const Vec3 a = states[stitch.panelA].positions[stitch.pointA];
            const Vec3 b = states[stitch.panelB].positions[stitch.pointB];
            closed = closed && length(a - b) <= sim::joinedWithin;
            if (session.panelShown(panels[stitch.panelA].id) && session.panelShown(panels[stitch.panelB].id)) {
                threads.points.insert(threads.points.end(), {pointOf(a), pointOf(b)});
            }
        }
        if (closed && !chosen) {
            continue;
        }
        Lines edges = edgesOf(id, colour, chosen ? selectedSeamWidth : seamWidth);
        for (Lines* lines : {&edges, &threads}) {
            if (lines->points.empty()) {
                continue;
            }
            if (chosen) {
                selected.push_back(std::move(*lines));
            } else {
                scene.lines.push_back(std::move(*lines));
            }
        }
    }
    for (const SeamId id : options.seams) {
        if (!doc.contains(id) || doc.get(id).on || !session.seamShown(id)) {
            continue;
        }
        if (Lines edges = edgesOf(id, selectedColour, selectedSeamWidth); !edges.points.empty()) {
            selected.push_back(std::move(edges));
        }
    }
    for (Lines& lines : selected) {
        for (const Point& point : lines.points) {
            include(scene.chosen, {point.x, point.y, point.z});
        }
        scene.lines.push_back(std::move(lines));
    }
}

// The selected panel's lines on the cloth as it is now: the hip lines of its pleats (hipLinesOf) in the table's
// teal, and the lines drawn inside it in grey. The cloth has no particles along a line: each piece of it that
// crosses a triangle of the flat panel is drawn where the cloth has that triangle.
void addPanelLines(Scene& scene,
                   const session::Session& session,
                   const SceneOptions& options) {
    if (!options.selected || !session.panelShown(*options.selected)) {
        return;
    }
    const auto [panel, placed] = shownPanel(session, *options.selected);
    const PanelResult* shape = findBy(session.editor().shapes().panels, *options.selected, &PanelResult::panel);
    if (!panel || !shape) {
        return;
    }
    // The pieces of the flat line from `from` to `to`, two points each, where the cloth has them.
    const auto onCloth = [&](Vec2 from, Vec2 to, std::vector<Point>& points) {
        const Vec2 way = to - from;
        for (const auto& t : panel->triangles) {
            const std::array<Vec2, 3> corner{panel->points[t[0]], panel->points[t[1]], panel->points[t[2]]};
            const double area = cross(corner[1] - corner[0], corner[2] - corner[0]);
            if (std::abs(area) < 1e-12) {
                continue;
            }
            // The share of the line inside the triangle: on the inner side of each of its three sides.
            double low = 0.0;
            double high = 1.0;
            for (int s = 0; s < 3 && low < high; ++s) {
                const Vec2 a = corner[s];
                const Vec2 side = corner[(s + 1) % 3] - a;
                const double at = cross(side, from - a) * area;
                const double rate = cross(side, way) * area;
                if (std::abs(rate) < 1e-12) {
                    if (at < 0.0) {
                        high = low;
                    }
                } else if (rate > 0.0) {
                    low = std::max(low, -at / rate);
                } else {
                    high = std::min(high, -at / rate);
                }
            }
            if (high - low < 1e-9) {
                continue;
            }
            // A spot of the flat triangle, where the cloth has it.
            const auto spot = [&](double share) {
                const Vec2 p = from + way * share;
                const double u = cross(corner[2] - corner[1], p - corner[1]) / area;
                const double v = cross(corner[0] - corner[2], p - corner[2]) / area;
                return pointOf(placed[t[0]] * u + placed[t[1]] * v + placed[t[2]] * (1.0 - u - v));
            };
            points.insert(points.end(), {spot(low), spot(high)});
        }
    };
    Lines hips{.points = {}, .colour = hipLineColour, .width = hipLineWidth * static_cast<float>(options.pixel), .lift = seamLift};
    for (const HipLine& hip : hipLinesOf(shape->pattern)) {
        onCloth(hip.from, hip.to, hips.points);
    }
    if (!hips.points.empty()) {
        scene.lines.push_back(std::move(hips));
    }
    Lines drawn{.points = {}, .colour = drawnLineColour, .width = drawnLineWidth * static_cast<float>(options.pixel), .lift = seamLift};
    for (const InternalLine& line : shape->pattern.lines) {
        const std::vector<Vec2> along = linePoints(line);
        for (std::size_t k = 0; k + 1 < along.size(); ++k) {
            onCloth(along[k], along[k + 1], drawn.points);
        }
    }
    if (!drawn.points.empty()) {
        scene.lines.push_back(std::move(drawn));
    }
}

// The tape of a measurement on the body, worked out once and kept.
const BodyShape::Laid& laidOn(BodyShape& body,
                              const std::vector<SurfaceSpot>& spots,
                              TapeLie lie) {
    const auto same = [&](const BodyShape::Laid& laid) { return laid.spots == spots && laid.lie == lie; };
    if (const auto found = std::ranges::find_if(body.tapes, same); found != body.tapes.end()) {
        return *found;
    }
    const std::optional<sim::Tape> tape = sim::tapeThrough(*body.of, spots, lie);
    body.tapes.push_back({spots, lie, tape ? pointsOf(tape->round) : std::vector<Point>{}, tape ? tape->closed : true});
    return body.tapes.back();
}

// Where the cloth has a spot of its flat panel now: between the particles of the flat triangle it is in, or, when
// the outline has changed so that it is in none, at the particle nearest it.
Vec3 onCloth(const PanelMesh& panel,
             std::span<const Vec3> placed,
             Vec2 flat) {
    for (const auto& t : panel.triangles) {
        const std::array<Vec2, 3> corner{panel.points[t[0]], panel.points[t[1]], panel.points[t[2]]};
        const double area = cross(corner[1] - corner[0], corner[2] - corner[0]);
        if (std::abs(area) < 1e-12) {
            continue;
        }
        const double u = cross(corner[2] - corner[1], flat - corner[1]) / area;
        const double v = cross(corner[0] - corner[2], flat - corner[2]) / area;
        constexpr double edge = -1e-9;  // a spot on a side between two triangles is in both
        if (u >= edge && v >= edge && 1.0 - u - v >= edge) {
            return placed[t[0]] * u + placed[t[1]] * v + placed[t[2]] * (1.0 - u - v);
        }
    }
    const auto nearest = std::ranges::min(std::views::iota(std::size_t{0}, panel.points.size()), {},
                                          [&](std::size_t i) { return length(panel.points[i] - flat); });
    return placed[nearest];
}

// The spot of the cloth pressed last: a plain blue dot where the cloth has it now, seen from either side, so that the dot
// on the table says which side of the panel faces the eye.
void addClothSpot(Scene& scene,
                  const session::Session& session,
                  const session::ClothSpot& spot) {
    if (!session.panelShown(spot.panel)) {
        return;
    }
    const auto [panel, placed] = shownPanel(session, spot.panel);
    if (!panel || panel->points.empty()) {
        return;
    }
    scene.markers.push_back({.place = pointOf(onCloth(*panel, placed, spot.flat)),
                             .facing = std::nullopt,
                             .colour = clothSpotColour,
                             .radius = clothSpotRadius,
                             .rim = false});
}

// The lines of a tape: its loop, or its path.
void addTape(Scene& scene,
             const BodyShape::Laid& laid,
             Colour colour,
             float width) {
    Lines lines{.points = {}, .colour = colour, .width = width, .lift = seamLift, .behind = tapeUnderCloth};
    const std::size_t pieces = laid.closed ? laid.round.size() : laid.round.size() - std::min<std::size_t>(laid.round.size(), 1);
    for (std::size_t i = 0; i < pieces; ++i) {
        lines.points.insert(lines.points.end(), {laid.round[i], laid.round[(i + 1) % laid.round.size()]});
    }
    if (!lines.points.empty()) {
        scene.lines.push_back(std::move(lines));
    }
}

// The way the body faces at a spot.
Point faceOf(const BodyShape& body,
             const SurfaceSpot& spot) {
    if (spot.triangle >= body.of->triangles.size()) {
        return {0.0F, 1.0F, 0.0F};
    }
    const auto& [a, b, c] = body.of->triangles[spot.triangle];
    return normalOf(cross(body.of->points[b] - body.of->points[a], body.of->points[c] - body.of->points[a]));
}

// A dot on every spot a tape along the skin goes through.
void addEnds(Scene& scene,
             const BodyShape& body,
             const std::vector<SurfaceSpot>& spots,
             Colour colour) {
    for (const SurfaceSpot& spot : spots) {
        if (const std::optional<Vec3> at = sim::placeOf(*body.of, spot)) {
            scene.markers.push_back({pointOf(*at), faceOf(body, spot), colour});
        }
    }
}

// Where a tape's length is written: round a loop, anywhere on it; along a path, in its middle by length,
// where the body must face the eye at both ends of the path.
Label labelOf(const BodyShape& body,
              const BodyShape::Laid& laid,
              double length,
              Colour colour) {
    Label label{.places = {}, .facing = {}, .text = std::format("{:.1f} cm", length), .colour = colour, .beside = Beside::Below};
    if (laid.round.empty()) {
        return label;
    }
    if (laid.closed) {
        label.places = laid.round;
        return label;
    }
    label.beside = Beside::Right;
    double whole = 0.0;
    for (std::size_t i = 0; i + 1 < laid.round.size(); ++i) {
        whole += length3(laid.round[i], laid.round[i + 1]);
    }
    double walked = 0.0;
    Point middle = laid.round.back();
    for (std::size_t i = 0; i + 1 < laid.round.size(); ++i) {
        const double piece = length3(laid.round[i], laid.round[i + 1]);
        if (piece > 0.0 && walked + piece >= whole / 2.0) {
            const auto along = static_cast<float>((whole / 2.0 - walked) / piece);
            const Point a = laid.round[i];
            const Point b = laid.round[i + 1];
            middle = {a.x + (b.x - a.x) * along, a.y + (b.y - a.y) * along, a.z + (b.z - a.z) * along};
            break;
        }
        walked += piece;
    }
    label.places = {middle};
    label.facing = {faceOf(body, laid.spots.front()), faceOf(body, laid.spots.back())};
    return label;
}

// A line round the body for every measurement asked for and not hidden that is placed on it, with its length
// written beside it and a dot on each spot of one along the skin; and the spots clicked so far
// for a tape along the skin.
void addTapes(Scene& scene,
              const session::Session& session,
              const SceneOptions& options,
              BodyShape& body) {
    const Document& doc = session.document();
    for (const MeasurementId id : doc.measurements()) {
        const Measurement& measured = doc.get(id);
        const bool lit = options.litMeasurement == id;
        if (!measured.placed() || !(lit || (options.measures && session.measurementShown(id)))) {
            continue;
        }
        const BodyShape::Laid& laid = laidOn(body, measured.spots, measured.lie);
        const Colour colour = lit ? selectedColour : tapeColour;
        addTape(scene, laid, colour, (lit ? litTapeWidth : tapeWidth) * static_cast<float>(options.pixel));
        if (laid.round.empty()) {
            continue;
        }
        scene.labels.push_back(labelOf(body, laid, measured.length, lit ? selectedColour : tapeTextColour));
        if (!laid.closed) {
            addEnds(scene, body, measured.spots, colour);
        }
    }
    if (options.spotsSoFar.empty()) {
        return;
    }
    // Each spot marked by a dot, and the way between them once there are two.
    addEnds(scene, body, options.spotsSoFar, selectedColour);
    if (options.spotsSoFar.size() >= 2) {
        addTape(scene, laidOn(body, options.spotsSoFar, TapeLie::Along), selectedColour, litTapeWidth * static_cast<float>(options.pixel));
    }
}

// The ground: a line every 10 cm for two metres around the middle, stronger every metre.
void addFloor(Scene& scene,
              float height) {
    Lines fine{{}, {1.0F, 1.0F, 1.0F, 0.06F}};
    Lines metres{{}, {1.0F, 1.0F, 1.0F, 0.18F}};
    constexpr int reach = 200;
    for (int at = -reach; at <= reach; at += 10) {
        Lines& into = at % 100 == 0 ? metres : fine;
        const auto a = static_cast<float>(at);
        constexpr auto r = static_cast<float>(reach);
        into.points.insert(into.points.end(), {{a, height, -r}, {a, height, r}, {-r, height, a}, {r, height, a}});
    }
    scene.lines.push_back(std::move(fine));
    scene.lines.push_back(std::move(metres));
}

}  // namespace

std::vector<Point> normalsOf(const std::vector<Point>& points,
                             const std::vector<std::uint32_t>& triangles) {
    std::vector<Vec3> sums(points.size());
    const auto at = [&](std::uint32_t i) { return spaceOf(points[i]); };
    for (std::size_t t = 0; t + 2 < triangles.size(); t += 3) {
        const std::uint32_t a = triangles[t];
        const std::uint32_t b = triangles[t + 1];
        const std::uint32_t c = triangles[t + 2];
        if (a >= points.size() || b >= points.size() || c >= points.size()) {
            continue;
        }
        const Vec3 face = cross(at(b) - at(a), at(c) - at(a));  // its length is twice the area
        sums[a] = sums[a] + face, sums[b] = sums[b] + face, sums[c] = sums[c] + face;
    }
    std::vector<Point> normals;
    normals.reserve(points.size());
    for (const Vec3& sum : sums) {
        normals.push_back(normalOf(sum));
    }
    return normals;
}

namespace {

// A panel's cloth as thick as its fabric. Each particle has four points: half the thickness out of the middle on
// the front of the cloth (point i) and on its back (point i + particles), so that the sheets have its thickness
// between them; and the same two again (i + 2 particles, i + 3 particles) facing out across the outline, for the
// band that joins the sheets there, so that it is lit as an edge and not as the face. Triangles are added by the
// caller, and so are the points beside creases.
void addSides(Surface& surface,
              const PanelMesh& panel,
              std::span<const Vec3> places,
              std::span<const Vec3> normals) {
    const std::size_t particles = places.size();
    // Out of the panel, across its outline: the outline runs counter-clockwise seen from the front.
    std::vector<Vec3> outwards(particles);
    for (const EdgeParticles& edge : panel.edges) {
        for (std::size_t k = 0; k + 1 < edge.points.size(); ++k) {
            const std::uint32_t a = edge.points[k];
            const std::uint32_t b = edge.points[k + 1];
            if (a >= particles || b >= particles) {
                continue;
            }
            const Vec3 out = cross(places[b] - places[a], normals[a] + normals[b]);
            outwards[a] = outwards[a] + out, outwards[b] = outwards[b] + out;
        }
    }
    const double half = panel.thickness / 2.0;
    surface.sides = 4;
    surface.points.reserve(particles * 4);
    surface.normals.reserve(particles * 4);
    for (const bool band : {false, true}) {
        for (const double out : {half, -half}) {
            for (std::size_t k = 0; k < particles; ++k) {
                surface.points.push_back(pointOf(places[k] + normals[k] * out));
                surface.normals.push_back(band && length(outwards[k]) > 0.0 ? normalOf(outwards[k]) : pointOf(normals[k]));
            }
        }
    }
}

// How far from a crease's line, in cm on the flat panel, the cloth is drawn round the crease: 1.25 times its
// thickness, which rounds the outside of a fold by about the cloth's thickness, and never less than this.
constexpr double roundBeside = 0.3;

// The sharpest turn a fold is drawn round: pressed flat, one side on the other, a nose still has a width.
constexpr double mostRoundTurn = 150.0 * std::numbers::pi / 180.0;

// The nose of a fold at one particle of a crease: a piece of a circle that both sides run into, `reach` from
// where they meet, in place of the edge they would meet in.
struct Nose {
    std::array<Vec3, 2> into{};  // from the particle into its left and its right side, across the line
    double turn = 0.0;           // how far the cloth turns over the fold; 0: it lies flat and there is no nose
    double radius = 0.0;
    double reach = 0.0;

    // How much of the way round to the line the cloth `x` cm from it is: 0 where its side runs into the circle,
    // `reach` from the line, 1 on the line. The cloth of the last `reach` of a side is laid evenly on the circle.
    double roundAt(double x) const { return turn > 0.0 ? std::max(0.0, 1.0 - x / reach) : 0.0; }
    // How far the cloth there on one side (0 the left, 1 the right) is drawn from where that side's flat face
    // would have it.
    Vec3 liftAt(std::size_t side,
                double x) const {
        if (turn <= 0.0 || x >= reach) {
            return {};
        }
        const Vec3 other = into[1 - side] - into[side] * dot(into[side], into[1 - side]);
        if (length(other) <= 0.0) {
            return {};
        }
        const double angle = turn / 2.0 * roundAt(x);
        return into[side] * (reach - radius * std::sin(angle) - x) + normalized(other) * (radius * (1.0 - std::cos(angle)));
    }
    // How far the line itself is drawn back from where the sides would meet.
    Vec3 liftOfTheLine() const {
        const Vec3 between = into[0] + into[1];
        return turn > 0.0 && length(between) > 0.0 ? normalized(between) * (radius * (1.0 / std::cos(turn / 2.0) - 1.0)) : Vec3{};
    }
};

// The triangles of a panel's two sheets, each of the front followed by the same of the back, and of the band
// along its outline that joins them. A fold is drawn round, not as a sharp line: a triangle that touches a
// crease has points of its own beside it (Surface::between), lit as the cloth on that side of the crease lies,
// and is cut in pieces there, and the cloth between those points and the crease is bent round (Nose). A closed
// seam with a fold is lit round in the same way: `sewn` says, for each particle, whether a shut stitch of one holds it,
// and the cloth beside two such neighbours on the outline is lit as the panel lies there, up to the band. A
// particle a stitch holds is drawn where it is, with the other cloth.
void addSheets(Surface& surface,
               const PanelMesh& panel,
               std::span<const Vec3> places,
               std::span<const char> sewn) {
    const auto particles = static_cast<std::uint32_t>(places.size());
    struct Corner {
        std::uint32_t front, back;
    };
    const auto add = [&](Corner a, Corner b, Corner c) {
        surface.triangles.insert(surface.triangles.end(), {a.front, b.front, c.front, a.back, b.back, c.back});
    };
    const auto particle = [&](std::uint32_t k) { return Corner{k, k + particles}; };
    // The way each crease's line runs at its particles, on the flat panel and in space, and the sides of
    // triangles along it.
    std::vector<Vec2> along(particles);
    std::vector<Vec3> runs(particles);
    std::vector<char> creased(particles, 0);
    std::vector<std::pair<std::uint32_t, std::uint32_t>> onACrease;
    const auto lineAlong = [&](std::uint32_t a, std::uint32_t b) {
        for (const std::uint32_t end : {a, b}) {
            if (!creased[end]) {
                creased[end] = 1, along[end] = normalized(panel.points[b] - panel.points[a]);
            }
            const Vec3 way = places[b] - places[a];
            runs[end] = runs[end] + (dot(panel.points[b] - panel.points[a], along[end]) < 0.0 ? way * -1.0 : way);
        }
        onACrease.emplace_back(std::minmax(a, b));
    };
    for (const Hinge& hinge : panel.hinges) {
        if (hinge.a >= particles || hinge.b >= particles || hinge.crease >= panel.creases.size()) {
            continue;
        }
        const CreaseLine& crease = panel.creases[hinge.crease];
        if (crease.hold <= 0.0 || (crease.angle == 0.0 && crease.endAngle == 0.0)) {
            continue;
        }
        if (panel.roundOf(crease) > 0.0) {
            continue;  // the cloth itself is round there
        }
        lineAlong(hinge.a, hinge.b);
    }
    if (sewn.size() == particles) {
        for (const EdgeParticles& edge : panel.edges) {
            for (std::size_t k = 0; k + 1 < edge.points.size(); ++k) {
                const std::uint32_t a = edge.points[k];
                const std::uint32_t b = edge.points[k + 1];
                if (a < particles && b < particles && sewn[a] && sewn[b]) {
                    lineAlong(a, b);
                }
            }
        }
    }
    std::ranges::sort(onACrease);
    const auto isCreaseSide = [&](std::uint32_t a, std::uint32_t b) {
        return creased[a] && creased[b] && std::ranges::binary_search(onACrease, std::minmax(a, b));
    };
    const auto within = [&](const std::array<std::uint32_t, 3>& t) { return t[0] < particles && t[1] < particles && t[2] < particles; };
    const auto onTheRight = [&](std::uint32_t k, Vec2 point) { return cross(along[k], point - panel.points[k]) < 0.0; };
    const auto middleOf = [&](const std::array<std::uint32_t, 3>& t) {
        return (panel.points[t[0]] + panel.points[t[1]] + panel.points[t[2]]) * (1.0 / 3.0);
    };
    // At each particle of a crease, the faces on the left of its line added up and those on its right, and the
    // way from the particle into each of the two.
    struct Side {
        Vec3 faces, into;
    };
    std::vector<Side> left(onACrease.empty() ? 0 : particles);
    std::vector<Side> right(left.size());
    if (!onACrease.empty()) {
        for (const auto& t : panel.triangles) {
            if (!within(t)) {
                continue;
            }
            const Vec3 face = cross(places[t[1]] - places[t[0]], places[t[2]] - places[t[0]]);
            const Vec3 middle = (places[t[0]] + places[t[1]] + places[t[2]]) * (1.0 / 3.0);
            for (const std::uint32_t k : t) {
                if (!creased[k]) {
                    continue;
                }
                Side& side = (onTheRight(k, middleOf(t)) ? right : left)[k];
                side.faces = side.faces + face, side.into = side.into + (middle - places[k]);
            }
        }
    }
    const double half = panel.thickness / 2.0;
    const double reach = std::max(roundBeside, 1.25 * panel.thickness);
    const auto move = [&](std::uint32_t k, Vec3 by) {
        for (std::uint32_t layer = 0; layer < 4; ++layer) {
            Point& point = surface.points[k + layer * particles];
            point = pointOf(spaceOf(point) + by);
        }
    };
    std::vector<Nose> noses(left.size());
    // The way the cloth faces `x` cm from the line on one side of the crease at particle k: as that side's faces
    // lie, turning evenly towards the way the cloth faces on the line.
    const auto litOnTheNose = [&](std::uint32_t k, bool rightOfIt, double x) {
        const Vec3 faces = (rightOfIt ? right : left)[k].faces;
        const Vec3 facing = length(faces) > 0.0 ? normalized(faces) : spaceOf(surface.normals[k]);
        const double round = noses[k].roundAt(x);
        const Vec3 between = facing * (1.0 - round) + spaceOf(surface.normals[k]) * round;
        return length(between) > 0.0 ? normalized(between) : facing;
    };
    for (std::uint32_t k = 0; k < noses.size(); ++k) {
        if (!creased[k] || (k < sewn.size() && sewn[k]) || length(left[k].into) <= 0.0 || length(right[k].into) <= 0.0) {
            continue;
        }
        const Vec3 way = length(runs[k]) > 0.0 ? normalized(runs[k]) : Vec3{};
        const auto acrossTheLine = [&](Vec3 into) {
            const Vec3 out = into - way * dot(into, way);
            return length(out) > 0.0 ? normalized(out) : Vec3{};
        };
        Nose& nose = noses[k];
        nose.into = {acrossTheLine(left[k].into), acrossTheLine(right[k].into)};
        const double turn = std::min(std::numbers::pi - std::acos(std::clamp(dot(nose.into[0], nose.into[1]), -1.0, 1.0)), mostRoundTurn);
        constexpr double flat = 0.05_rad;  // less is not a fold to round
        if (turn < flat || length(nose.into[0]) <= 0.0 || length(nose.into[1]) <= 0.0) {
            continue;
        }
        nose.turn = turn, nose.reach = reach, nose.radius = reach / std::tan(turn / 2.0);
        move(k, nose.liftOfTheLine());
    }
    // Particles off the line that lie within reach of it are on the round too: each by the crease it is nearest to.
    if (!noses.empty()) {
        std::vector<std::pair<double, std::uint32_t>> nearest(particles, {reach, 0});
        for (const auto& t : panel.triangles) {
            if (!within(t)) {
                continue;
            }
            for (const std::uint32_t k : t) {
                for (const std::uint32_t j : t) {
                    if (creased[k] && !creased[j]) {
                        if (const double x = std::abs(cross(along[k], panel.points[j] - panel.points[k])); x < nearest[j].first) {
                            nearest[j] = {x, k};
                        }
                    }
                }
            }
        }
        for (std::uint32_t j = 0; j < particles; ++j) {
            const auto [x, k] = nearest[j];
            if (x >= reach || noses[k].turn <= 0.0) {
                continue;
            }
            const bool rightOfIt = onTheRight(k, panel.points[j]);
            move(j, noses[k].liftAt(rightOfIt ? 1 : 0, x));
            surface.normals[j] = surface.normals[j + particles] = pointOf(litOnTheNose(k, rightOfIt, x));
        }
    }
    // The points from a crease's particle k towards particle `to`, the nearer first: where the round ends, and,
    // of cloth thick enough for its nose to show, one half way there. Each has a point on the front and on the
    // back of the cloth.
    struct Round {
        std::array<Corner, 2> at{};
        std::size_t count = 0;
        std::uint32_t to = 0;
        std::int32_t next = -1;  // of the same particle
    };
    // Those made, and each particle's first: a side two triangles share is asked for by both.
    std::vector<Round> rounds;
    std::vector<std::int32_t> firstRound(left.size(), -1);
    const auto madeAlready = [&](std::uint32_t k, std::uint32_t to) -> const Round* {
        for (std::int32_t n = firstRound.empty() ? -1 : firstRound[k]; n >= 0; n = rounds[n].next) {
            if (rounds[n].to == to) {
                return &rounds[n];
            }
        }
        return nullptr;
    };
    if (!onACrease.empty()) {
        // Room at once for what the rounds add: a crease's particle has some six sides, each with its points.
        const auto most = static_cast<std::size_t>(std::ranges::count(creased, char{1})) * 6;
        rounds.reserve(most);
        surface.points.reserve(surface.points.size() + most * 4);
        surface.normals.reserve(surface.normals.size() + most * 4);
        surface.between.reserve(most * 4);
        surface.triangles.reserve(panel.triangles.size() * 6 + most * 24);
    }
    const auto round = [&](std::uint32_t k, std::uint32_t to, bool rightOfIt) -> Round {
        if (const Round* found = madeAlready(k, to)) {
            return *found;
        }
        Round made{.to = to, .next = firstRound[k]};
        const double away = std::abs(cross(along[k], panel.points[to] - panel.points[k]));
        const double most = creased[to] ? 0.4 : 0.8;  // of the way there, so that two from the two ends do not meet
        const double whole = away * most > reach ? reach / away : most;
        const Nose& nose = noses[k];
        made.count = reach > roundBeside ? 2 : 1;
        for (std::size_t n = 0; n < made.count; ++n) {
            const double share = whole * static_cast<double>(n + 1) / static_cast<double>(made.count);
            const Vec3 place = places[k] + (places[to] - places[k]) * share + nose.liftAt(rightOfIt ? 1 : 0, share * away);
            const Vec3 lit = litOnTheNose(k, rightOfIt, share * away);
            const auto front = static_cast<std::uint32_t>(surface.points.size());
            for (const double out : {half, -half}) {
                surface.points.push_back(pointOf(place + lit * out));
                surface.normals.push_back(pointOf(lit));
                surface.between.push_back({.from = k, .to = to, .share = static_cast<float>(share)});
            }
            made.at[n] = {front, front + 1};
        }
        firstRound[k] = static_cast<std::int32_t>(rounds.size());
        rounds.push_back(made);
        return made;
    };
    for (const auto& t : panel.triangles) {
        const bool touches = within(t) && ((creased[t[0]] != 0) || (creased[t[1]] != 0) || (creased[t[2]] != 0));
        // Whether the side from each corner to the next lies along a crease.
        std::array<bool, 3> lies{};
        if (touches) {
            for (std::size_t i = 0; i < 3; ++i) {
                lies[i] = isCreaseSide(t[i], t[(i + 1) % 3]);
            }
        }
        // One in the corner of two creases is too small to cut.
        if (!touches || std::ranges::count(lies, true) > 1) {
            add(particle(t[0]), particle(t[1]), particle(t[2]));
            continue;
        }
        const Vec2 middle = middleOf(t);
        // What is left of the triangle with the cloth beside its creases cut off, corner after corner.
        std::array<Corner, 6> rest{};
        std::size_t kept = 0;
        for (std::size_t i = 0; i < 3; ++i) {
            const std::uint32_t k = t[i];
            const std::uint32_t next = t[(i + 1) % 3];
            const std::uint32_t before = t[(i + 2) % 3];
            if (!creased[k]) {
                rest[kept++] = particle(k);
            } else if (lies[i]) {
                // The strip along the crease from this corner to the next.
                const Round here = round(k, before, onTheRight(k, middle));
                const Round there = round(next, before, onTheRight(next, middle));
                Corner from = particle(k);
                Corner to = particle(next);
                for (std::size_t n = 0; n < here.count; ++n) {
                    add(from, to, there.at[n]);
                    add(from, there.at[n], here.at[n]);
                    from = here.at[n], to = there.at[n];
                }
                rest[kept++] = from, rest[kept++] = to;
            } else if (!lies[(i + 2) % 3]) {
                // The tip at a corner that alone is on a crease.
                const Round back = round(k, before, onTheRight(k, middle));
                const Round on = round(k, next, onTheRight(k, middle));
                add(particle(k), on.at[0], back.at[0]);
                for (std::size_t n = 1; n < on.count; ++n) {
                    add(back.at[n - 1], on.at[n - 1], on.at[n]);
                    add(back.at[n - 1], on.at[n], back.at[n]);
                }
                rest[kept++] = back.at[back.count - 1], rest[kept++] = on.at[on.count - 1];
            }
        }
        for (std::size_t i = 1; i + 1 < kept; ++i) {
            add(rest[0], rest[i], rest[i + 1]);
        }
    }
    // The band along the outline, of the points that face out across it, and through the points of a fold's
    // round that lie on the outline: its front faces out.
    const auto edgeOf = [&](std::uint32_t k) { return Corner{k + 2 * particles, k + 3 * particles}; };
    for (const EdgeParticles& edge : panel.edges) {
        for (std::size_t k = 0; k + 1 < edge.points.size(); ++k) {
            const std::uint32_t a = edge.points[k];
            const std::uint32_t b = edge.points[k + 1];
            if (a >= particles || b >= particles) {
                continue;
            }
            Corner last = edgeOf(a);
            const auto on = [&](Corner next) {
                surface.triangles.insert(surface.triangles.end(), {last.front, last.back, next.back, last.front, next.back, next.front});
                last = next;
            };
            if (const Round* found = madeAlready(a, b)) {
                for (std::size_t n = 0; n < found->count; ++n) {
                    on(found->at[n]);
                }
            }
            if (const Round* found = madeAlready(b, a)) {
                for (std::size_t n = found->count; n > 0; --n) {
                    on(found->at[n - 1]);
                }
            }
            on(edgeOf(b));
        }
    }
}

BodyShape shapeOf(const std::shared_ptr<const BodySurface>& body) {
    Shape shape;
    shape.points = pointsOf(body->points);
    shape.triangles.reserve(body->triangles.size() * 3);
    for (const auto& t : body->triangles) {
        shape.triangles.insert(shape.triangles.end(), t.begin(), t.end());
    }
    shape.normals = normalsOf(shape.points, shape.triangles);
    return {.of = body, .shape = std::make_shared<const Shape>(std::move(shape)), .box = bounds(std::span<const Vec3>(body->points))};
}  // NOLINT(clang-analyzer-cplusplus.NewDeleteLeaks): a false alarm: the shared pointer owns the Shape it made

}  // namespace

namespace {

// Of each particle of a panel, how sharply the cloth is bent across the sides it is on, more or less than as cut: the
// sharpest. Two triangles turned against each other by an angle are cloth bent round a radius of the distance between
// their middles, for each rad. O(triangles), and it asks for memory: for a developer's eyes, not in a step.
std::vector<float> bent(const PanelMesh& mesh,
                        std::span<const Vec3> positions) {
    std::vector<float> sharpest(positions.size(), 0.0F);
    const auto areaOf = [&](std::uint32_t a, std::uint32_t b, std::uint32_t far) {
        return std::abs(cross(mesh.points[b] - mesh.points[a], mesh.points[far] - mesh.points[a])) / 2.0;
    };
    for (const cloth::SideAtRest& side : cloth::bendsAtRest(mesh, {}).sides) {
        const double areas = areaOf(side.a, side.b, side.left) + areaOf(side.a, side.b, side.right);
        if (areas <= 0.0) {
            continue;
        }
        const double turned =
            std::remainder(cloth::turnOf(positions[side.a], positions[side.b], positions[side.left], positions[side.right]) - side.turn,
                           2.0 * std::numbers::pi);
        const auto curvature = static_cast<float>(std::abs(turned) * length(mesh.points[side.b] - mesh.points[side.a]) / areas);
        for (const std::uint32_t end : {side.a, side.b}) {
            sharpest[end] = std::max(sharpest[end], curvature);
        }
    }
    return sharpest;
}

// Of each particle of a panel, what the colouring shows: for threads, the value of its triangles furthest from none.
// O(triangles).
std::vector<float> deformed(const PanelMesh& mesh,
                            const cloth::PanelMotion& motion,
                            ClothColouring by) {
    const std::span<const Vec3> positions = motion.positions;
    if (by == ClothColouring::PressedOn) {
        return motion.pressedOn.size() == positions.size() ? motion.pressedOn : std::vector<float>(positions.size(), 0.0F);
    }
    if (by == ClothColouring::NearCloth) {
        std::vector<float> nearness(positions.size(), 0.0F);
        for (std::size_t k = 0; k < nearness.size() && k < motion.roomToCloth.size(); ++k) {
            nearness[k] = motion.roomToCloth[k] == cloth::NearCloth::nothingNear ? 0.0F : motion.roomToCloth[k] >= -static_cast<float>(cloth::SolverSettings{}.thicknessTolerance) ? 1.0F : 2.0F;
        }
        return nearness;
    }
    if (by == ClothColouring::Seams) {
        std::vector<float> sewing(positions.size(), 0.0F);
        for (std::size_t k = 0; k < sewing.size() && k < motion.sewing.size(); ++k) {
            sewing[k] = static_cast<float>(motion.sewing[k]);
        }
        return sewing;
    }
    if (by == ClothColouring::Bent) {
        return bent(mesh, positions);
    }
    if (by == ClothColouring::Speed) {
        std::vector<float> speeds(positions.size(), 0.0F);
        for (std::size_t k = 0; k < speeds.size() && k < motion.velocities.size(); ++k) {
            speeds[k] = static_cast<float>(length(motion.velocities[k]));
        }
        return speeds;
    }
    const std::vector<cloth::TriangleAtRest> atRest = cloth::trianglesAtRest(mesh);
    std::vector<float> furthest(positions.size(), 0.0F);
    for (std::size_t t = 0; t < mesh.triangles.size(); ++t) {
        if (atRest[t].area <= 0.0) {
            continue;
        }
        const auto& [a, b, c] = mesh.triangles[t];
        const cloth::Strain strain = cloth::strainOf(cloth::threadsOf(atRest[t], positions[a], positions[b], positions[c]));
        const double value = by == ClothColouring::Sheared                   ? std::abs(strain.shear)
                             : std::abs(strain.warp) > std::abs(strain.weft) ? strain.warp
                                                                             : strain.weft;
        for (const std::uint32_t corner : mesh.triangles[t]) {
            if (std::abs(value) > std::abs(furthest[corner])) {
                furthest[corner] = static_cast<float>(value);
            }
        }
    }
    return furthest;
}

// A panel's cloth coloured by `values` of its particles, from `low` to `top`: one surface for each colour of `scale`,
// with the triangles whose particle furthest from none falls in it. A point of a layer shows particle
// k % particles(); one between two particles, the one of them that is further from none.
void addColoured(Scene& scene,
                 const Surface& surface,
                 const std::vector<float>& values,
                 std::span<const Colour> scale,
                 double low,
                 double top) {
    const std::size_t particles = surface.particles();
    const std::size_t layered = surface.points.size() - surface.between.size();
    const auto further = [](float one, float other) { return std::abs(one) > std::abs(other) ? one : other; };
    const auto valueAt = [&](std::uint32_t point) {
        if (point < layered) {
            return values[point % particles];
        }
        const Surface::Between& between = surface.between[point - layered];
        return further(values[between.from], values[between.to]);
    };
    std::vector<std::vector<std::uint32_t>> byColour(scale.size());
    for (std::size_t t = 0; t + 2 < surface.triangles.size(); t += 3) {
        const float value =
            further(further(valueAt(surface.triangles[t]), valueAt(surface.triangles[t + 1])), valueAt(surface.triangles[t + 2]));
        const double share = top > low ? (static_cast<double>(value) - low) / (top - low) : 0.0;
        const auto at =
            static_cast<std::size_t>(std::clamp(share * static_cast<double>(scale.size()), 0.0, static_cast<double>(scale.size() - 1)));
        byColour[at].insert(byColour[at].end(), surface.triangles.begin() + static_cast<std::ptrdiff_t>(t),
                            surface.triangles.begin() + static_cast<std::ptrdiff_t>(t) + 3);
    }
    for (std::size_t c = 0; c < scale.size(); ++c) {
        if (byColour[c].empty()) {
            continue;
        }
        Surface coloured = surface;
        coloured.triangles = std::move(byColour[c]);
        coloured.colour = Colour{scale[c].red, scale[c].green, scale[c].blue, surface.colour.alpha};
        coloured.back = behind(coloured.colour);
        scene.surfaces.push_back(std::move(coloured));
    }
}

}  // namespace

FabricColour backOf(const Fabric& fabric) {
    if (fabric.back) {
        return *fabric.back;
    }
    const Colour shade = behind(colourOf(fabric.front));
    const auto byte = [](float part) { return static_cast<std::uint8_t>(std::lround(part * 255.0F)); };
    return {byte(shade.red), byte(shade.green), byte(shade.blue)};
}

Scene sceneOf(const session::Session& session,
              const SceneOptions& options,
              BodyShape* body) {
    Scene scene;

    // A body being chosen is shown also while the avatar's is hidden: it is what is looked at.
    const bool shown = options.body || session.previewingBody();
    BodyShape made;
    BodyShape& kept = body ? *body : made;
    // Kept up to date while hidden too: framing asks for its box.
    if ((shown || body) && kept.of != session.sharedBody()) {
        kept = shapeOf(session.sharedBody());
    }
    if (shown) {
        Surface surface;
        surface.colour = bodyColour;
        surface.shape = kept.shape;
        if (options.bodyWire) {
            surface.wire = bodyWireColour;
        }
        if (options.seeThroughBody) {
            surface.colour.alpha = seeThroughBodyAlpha;
            surface.nearestOnly = true;
        }
        scene.surfaces.push_back(std::move(surface));
    }

    const Document& doc = session.document();
    const cloth::ClothSnapshot& cloth = clothOf(session);
    const std::vector<cloth::PanelRestShape>& panels = cloth.restShape->panels;
    const std::vector<cloth::PanelMotion>& states = cloth.motion.panels;
    Lines wire{{}, {0.1F, 0.12F, 0.16F, 0.55F}};
    std::vector<const PanelMesh*> meshes;
    for (const cloth::PanelRestShape& panel : panels) {
        meshes.push_back(panel.mesh.get());
    }
    const std::vector<std::vector<Vec3>> normals = sim::clothNormals(meshes, cloth.restShape->stitches, cloth::positionsOf(cloth.motion));
    // The particles a shut stitch of a seam with a fold holds: the two sides share a normal there
    // (sim::clothNormals), and the cloth beside them is lit as each side lies. A seam with no fold, as a dart's
    // legs or a side seam, is lit across as cloth inside a panel is: it is no line.
    std::vector<std::vector<char>> sewn(panels.size());
    for (const Stitch& stitch : cloth.restShape->stitches) {
        const std::size_t a = stitch.panelA;
        const std::size_t b = stitch.panelB;
        if (stitch.seam == SeamId{} || stitch.under != 0.0 || stitch.fold == 0.0 || a >= states.size() || b >= states.size()) {
            continue;
        }
        if (stitch.pointA >= states[a].positions.size() || stitch.pointB >= states[b].positions.size()) {
            continue;
        }
        if (length(states[a].positions[stitch.pointA] - states[b].positions[stitch.pointB]) > sim::joinedWithin) {
            continue;
        }
        for (const auto& [panel, point] : {std::pair{a, stitch.pointA}, std::pair{b, stitch.pointB}}) {
            if (sewn[panel].empty()) {
                sewn[panel].assign(states[panel].positions.size(), 0);
            }
            sewn[panel][point] = 1;
        }
    }
    std::vector<std::vector<float>> values(panels.size());  // of each panel's particles, for a colouring
    if (options.colouring != ClothColouring::Fabric) {
        // Red never stands for less: cloth at rest is not all red by its noise. A bend round 2 m, 0.1 cm/s or 0.1 Pa is none.
        scene.hottest = options.colouring == ClothColouring::Bent                                                      ? 0.005
                        : options.colouring == ClothColouring::Speed || options.colouring == ClothColouring::PressedOn ? 0.1
                                                                                                                       : 0.001;
        for (std::size_t i = 0; i < panels.size() && i < states.size(); ++i) {
            if (states[i].positions.size() == panels[i].mesh->points.size() && !states[i].positions.empty()) {
                values[i] = deformed(*panels[i].mesh, states[i], options.colouring);
                for (const float value : values[i]) {
                    scene.hottest = std::max<double>(scene.hottest, std::abs(value));
                }
            }
        }
    }
    for (std::size_t i = 0; i < panels.size() && i < states.size(); ++i) {
        const PanelMesh& panel = *panels[i].mesh;
        if (states[i].positions.size() != panel.points.size() || panel.triangles.empty() || !session.panelShown(panel.panel)) {
            continue;
        }
        const bool instance = doc.contains(panel.panel) && std::ranges::any_of(doc.operations(panel.panel), [&](OpId op) {
                                  return std::holds_alternative<Instance>(doc.get(op));
                              });
        const bool selected = (options.selected && *options.selected == panel.panel) || std::ranges::contains(options.others, panel.panel);
        Surface surface;
        // A panel taken out of the document is still in the mesh until that is made again.
        const Fabric fabric = doc.contains(panel.panel) ? doc.get(doc.fabricOf(panel.panel)) : Fabric{};
        const bool marked = instance && options.markInstances;
        surface.colour = marked ? instanceColour : colourOf(fabric.front);
        // Seen through, the cloth's two sides are one sheet of glass, as the see-through body is.
        const SimulationMode simulationMode = doc.contains(panel.panel) ? doc.get(panel.panel).simulationMode : SimulationMode::Active;
        if (simulationMode == SimulationMode::Deactivated) {
            surface.colour.alpha = inactiveAlpha;
            surface.nearestOnly = true;
        }
        const bool frozen = simulationMode == SimulationMode::Frozen;
        if (frozen || selected) {
            const float alpha = surface.colour.alpha;
            surface.colour = !selected ? frozenColour : frozen ? selectedFrozenColour : selectedPanelColour;
            surface.colour.alpha = alpha;
        }
        surface.back = behind(surface.colour);
        if (fabric.back && !marked && !frozen && !selected) {
            surface.back = colourOf(*fabric.back);
            surface.back->alpha = surface.colour.alpha;
        }
        surface.panel = panel.panel;
        if (selected) {
            for (const Vec3& p : states[i].positions) {
                include(scene.chosen, p);
            }
        }
        addSides(surface, panel, states[i].positions, normals[i]);
        addSheets(surface, panel, states[i].positions, sewn[i]);
        if (options.mesh) {
            for (const auto& t : panel.triangles) {
                for (std::size_t side = 0; side < 3; ++side) {
                    wire.points.insert(wire.points.end(), {surface.points[t[side]], surface.points[t[(side + 1) % 3]]});
                }
            }
        }
        if (values[i].empty()) {
            scene.surfaces.push_back(std::move(surface));
        } else {
            if (options.colouring == ClothColouring::Length) {
                addColoured(scene, surface, values[i], shorterToLonger, -scene.hottest, scene.hottest);
            } else if (options.colouring == ClothColouring::NearCloth) {
                addColoured(scene, surface, values[i], ofNearness, 0.0, static_cast<double>(ofNearness.size()));
            } else if (options.colouring == ClothColouring::Seams) {
                addColoured(scene, surface, values[i], ofSewing, 0.0, static_cast<double>(ofSewing.size()));
            } else if (options.colouring == ClothColouring::PressedOn && states[i].squeezed.size() == values[i].size()) {
                // One colour more, past the hottest, for the particles held between two parts of the avatar.
                std::array<Colour, heat.size() + 1> withSqueezed{};
                std::ranges::copy(heat, withSqueezed.begin());
                withSqueezed.back() = squeezedColour;
                const double past = scene.hottest * static_cast<double>(withSqueezed.size()) / static_cast<double>(heat.size());
                for (std::size_t k = 0; k < values[i].size(); ++k) {
                    values[i][k] = states[i].squeezed[k] ? static_cast<float>(past)
                                                         : std::min(values[i][k], static_cast<float>(scene.hottest) * 0.999F);
                }
                addColoured(scene, surface, values[i], withSqueezed, 0.0, past);
            } else {
                addColoured(scene, surface, values[i], heat, 0.0, scene.hottest);
            }
        }
    }
    if (options.floorGrid) {
        addFloor(scene, static_cast<float>(session.document().ground().height));
    }
    if (!wire.points.empty()) {
        scene.lines.push_back(std::move(wire));
    }
    addSeams(scene, session, options);
    addPanelLines(scene, session, options);
    if (options.sewing) {
        addSewing(scene, session, *options.sewing, static_cast<float>(options.pixel));
    }
    if (options.clothSpot) {
        addClothSpot(scene, session, *options.clothSpot);
    }
    // On the avatar's body only, which a body being chosen is not.
    if (shown && !session.previewingBody()) {
        addTapes(scene, session, options, kept);
    }
    return scene;
}

std::optional<Bounds3> extentOf(const session::Session& session,
                                const BodyShape* body) {
    std::optional<Bounds3> box =
        body && body->of == session.sharedBody() ? body->box : bounds(std::span<const Vec3>(session.shownBody().points));
    for (const cloth::PanelMotion& panel : clothOf(session).motion.panels) {
        if (session.panelShown(panel.id)) {
            for (const Vec3& p : panel.positions) {
                include(box, p);
            }
        }
    }
    return box;
}

}  // namespace twintailor::render
