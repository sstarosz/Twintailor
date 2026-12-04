#include "twintailor/sim/Layout.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <ranges>
#include <utility>
#include <vector>

#include "Arranging.h"
#include "twintailor/core/Drawing.h"

namespace twintailor::sim {

namespace {

// How an arrangement turns its panel: rolled in its own plane, then tilted
// about its horizontal axis, then turned about the vertical.
class Orientation {
public:
    explicit Orientation(const Arrangement& in)
        : cosRoll_(std::cos(radians(in.roll))), sinRoll_(std::sin(radians(in.roll))), cosTilt_(std::cos(radians(in.tilt))),
          sinTilt_(std::sin(radians(in.tilt))), cosTurn_(std::cos(radians(in.turn))), sinTurn_(std::sin(radians(in.turn))) {}

    // Where a direction of the panel's own points in space.
    Vec3 applied(Vec3 p) const {
        p = {p.x * cosRoll_ - p.y * sinRoll_, p.x * sinRoll_ + p.y * cosRoll_, p.z};
        p = {p.x, p.y * cosTilt_ - p.z * sinTilt_, p.y * sinTilt_ + p.z * cosTilt_};
        return {p.x * cosTurn_ + p.z * sinTurn_, p.y, -p.x * sinTurn_ + p.z * cosTurn_};
    }
    // The same undone: turn, tilt and roll back, in the opposite order.
    Vec3 undone(Vec3 p) const {
        p = {p.x * cosTurn_ - p.z * sinTurn_, p.y, p.x * sinTurn_ + p.z * cosTurn_};
        p = {p.x, p.y * cosTilt_ + p.z * sinTilt_, -p.y * sinTilt_ + p.z * cosTilt_};
        return {p.x * cosRoll_ + p.y * sinRoll_, -p.x * sinRoll_ + p.y * cosRoll_, p.z};
    }

private:
    double cosRoll_, sinRoll_, cosTilt_, sinTilt_, cosTurn_, sinTurn_;
};

// Standing upright a step in front of the body, where the table has the spot
// `anchor` of a panel.
Arrangement standingWhereTheTableHasIt(const Panel& panel, Vec2 anchor) {
    const Vec2 there = onTable(panel, anchor);
    // Into [low, high): how many times round it went, and where it lands.
    const auto wrapped = [](double at, double low, double high) {
        const double times = std::floor((at - low) / (high - low));
        return std::pair{at - times * (high - low), std::abs(times)};
    };
    const auto [x, roundsAcross] = wrapped(there.x, -standingAcross, standingAcross);
    const auto [y, roundsUp] = wrapped(there.y, standingLowest, standingHighest);
    Arrangement standing;
    standing.at = {x, y, unarrangedDistance + standingStepForward * (roundsAcross + roundsUp)};
    standing.roll = panel.angle;
    return standing;
}

// A stretch of a panel from side to side at one height: where its middle is, and how wide it is.
struct Row {
    double middle = 0.0, width = 0.0;
};

constexpr double rowEvery = 0.5;  // cm between the heights a panel is measured at
constexpr double gentle = 1.0;    // cm of width for each cm of height: the most a panel that tapers gently changes by
constexpr double forgiven = 1.0;  // cm of width by which a short stretch may change faster, as at a notch

// How wide a panel that tapers gently is, from its lowest point to its highest,
// for bending each height about a radius of its own. A panel whose width changes
// faster, as at a neckline, a sleeve's cap, a slanted edge or round a circle, has
// no rows: bending its narrow part tighter would curl it into whatever it is
// wrapped round.
class Rows {
public:
    Rows(const PanelMesh& mesh, const Bounds& box) : lowest_(box.min.y) {
        const double height = box.max.y - box.min.y;
        const auto count = static_cast<std::size_t>(std::clamp(height / rowEvery, 1.0, 400.0)) + 1;
        step_ = height / static_cast<double>(count - 1);
        rows_.reserve(count);
        for (std::size_t k = 0; k < count; ++k) {
            // Just inside the box, so that the lowest and the highest rows cross the sides.
            const double at = std::clamp(box.min.y + step_ * static_cast<double>(k), box.min.y + 1e-7, box.max.y - 1e-7);
            double left = 1e300, right = -1e300;
            for (const EdgeParticles& edge : mesh.edges)
                for (std::size_t i = 1; i < edge.points.size(); ++i) {
                    const Vec2 a = mesh.points[edge.points[i - 1]], b = mesh.points[edge.points[i]];
                    if ((a.y <= at) == (b.y <= at)) continue;
                    const double x = a.x + (at - a.y) / (b.y - a.y) * (b.x - a.x);
                    left = std::min(left, x);
                    right = std::max(right, x);
                }
            if (right < left) {  // no outline here: nothing to measure
                rows_.clear();
                return;
            }
            rows_.push_back({(left + right) / 2, right - left});
        }
        // Each row made as wide as a gentle taper from every other row would have it: one
        // that has to be widened by more than is forgiven shows that the panel is not gentle.
        std::vector<Row> eased = rows_;
        const double most = gentle * step_;
        for (std::size_t k = 1; k < eased.size(); ++k) eased[k].width = std::max(eased[k].width, eased[k - 1].width - most);
        for (std::size_t k = eased.size() - 1; k > 0; --k) eased[k - 1].width = std::max(eased[k - 1].width, eased[k].width - most);
        for (std::size_t k = 0; k < eased.size(); ++k)
            if (eased[k].width - rows_[k].width > forgiven) {
                rows_.clear();
                return;
            }
        rows_ = std::move(eased);
    }

    bool empty() const { return rows_.empty(); }
    double widest() const { return std::ranges::max(rows_, {}, &Row::width).width; }
    // The row at a height, between the two measured around it.
    Row at(double y) const {
        const double place = std::clamp((y - lowest_) / step_, 0.0, static_cast<double>(rows_.size() - 1));
        const std::size_t below = std::min(static_cast<std::size_t>(place), rows_.size() - 2);
        const double up = place - static_cast<double>(below);
        const Row a = rows_[below], b = rows_[below + 1];
        return {a.middle + (b.middle - a.middle) * up, a.width + (b.width - a.width) * up};
    }

private:
    std::vector<Row> rows_;
    double lowest_, step_ = 1.0;
};

// A flat point as the panel is worn with its pleats folded: where it lies, and how
// many layers of cloth behind the face. Each pleat's cloth goes back under the face
// from its visible fold to its inner fold, one layer behind, then forward again to
// where the fold is laid, two layers behind; what lies past a pleat closes up by it.
// The last pleat is folded first, so each earlier one finds the point where the
// flat panel has it.
struct Laid {
    Vec2 at;
    int behind = 0;
};
Laid laidFolded(const std::vector<Pleat>& pleats, Vec2 flat) {
    Laid laid{flat};
    for (const Pleat& pleat : pleats | std::views::reverse) {
        const double wide = length(pleat.end - pleat.start);
        if (wide < 1e-9) continue;
        const Vec2 along = normalized(pleat.end - pleat.start);
        const double u = dot(laid.at - pleat.start, along), depth = wide / 2.0;
        if (u <= 0.0) continue;
        if (u >= wide) {
            laid.at = laid.at - along * wide;
        } else if (pleat.foldAtStart) {  // the fold at the start: back to before it, then forward to it
            laid.at = laid.at - along * (u < depth ? 2.0 * u : wide);
            laid.behind += u < depth ? 1 : 2;
        } else {  // the fold at the end: on under the face after it, then back to it
            laid.at = laid.at - along * (u < depth ? 0.0 : 2.0 * u - wide);
            laid.behind += u < depth ? 2 : 1;
        }
    }
    return laid;
}

} // namespace

Vec2 onTable(const Panel& panel, Vec2 own) { return turned(own, panel.angle) + panel.at; }

Arrangement arrangementOf(const Document& doc, const PanelMesh& mesh) {
    if (!doc.contains(mesh.panel)) return {};
    const Panel& panel = doc.get(mesh.panel);
    if (panel.arrangement.placed) return panel.arrangement;
    return standingWhereTheTableHasIt(panel, mesh.anchor);
}

Arrangement firstPlace(const Panel& panel, const Pattern& outline) {
    if (!bounds(outline)) return {};
    // A panel placed again keeps the anchor it has: the mesh already uses it.
    const Vec2 anchor = anchorOf(panel.arrangement, outline);
    Arrangement place = standingWhereTheTableHasIt(panel, anchor);
    place.placed = true;
    place.anchor = anchor;
    return place;
}

Vec2 anchorOf(const Arrangement& arrangement, const Pattern& outline) {
    if (arrangement.anchor) return *arrangement.anchor;
    const std::optional<Bounds> box = bounds(outline);
    return box ? box->middle() : Vec2{};
}

Arrangement mirrored(const Arrangement& arrangement) {
    // In a mirror, turning about the vertical and rolling go the other way
    // round; tilting, about the axis the mirror stands across, and wrapping,
    // which bends both sides back alike, do not change.
    Arrangement image = arrangement;
    image.at.x = -arrangement.at.x;
    image.turn = -arrangement.turn;
    image.roll = -arrangement.roll;
    if (image.anchor) image.anchor->x = -image.anchor->x;
    return image;
}

Vec2 anchorAfterChange(const Document& doc, PanelId panel, const Pattern& before, const Pattern& after, Vec2 anchorBefore) {
    // How far each sewn edge's middle moved in the panel's own coordinates.
    struct SewnEdge {
        Vec2 by;
        bool sameLength;
    };
    std::vector<SewnEdge> sewn;
    const auto middle = [](const Pattern& pattern, const EdgeRef& edge) {
        const Edge& e = pattern.edge(edge);
        const Vec2 a = pattern.vertices[e.start].position, b = pattern.vertices[e.end].position;
        return (a + b) * 0.5;
    };
    for (const SeamId id : doc.seams()) {
        const Seam& seam = doc.get(id);
        for (const std::vector<SeamStretch>* side : {&seam.a, &seam.b})
            for (const SeamStretch& stretch : *side) {
                if (!(stretch.panel == panel)) continue;
                for (const SewnPart& part : partsOf(before, stretch)) {
                    const EdgeRef& edge = part.edge.edge;
                    if (!after.contains(edge)) continue;
                    sewn.push_back({middle(after, edge) - middle(before, edge), std::abs(after.length(edge) - before.length(edge)) < 0.01_cm});
                }
            }
    }
    const bool someKeptTheirLength = std::ranges::any_of(sewn, &SewnEdge::sameLength);
    Vec2 by{};
    int counted = 0;
    for (const SewnEdge& m : sewn)
        if (m.sameLength || !someKeptTheirLength) {
            by = by + m.by;
            ++counted;
        }
    if (counted == 0) {
        // Sewn to nothing: the middle of its box stays where it was.
        const Vec2 from = anchorOf({}, before), to = anchorOf({}, after);
        return anchorBefore + to - from;
    }
    return anchorBefore + Vec2{by.x / counted, by.y / counted};
}

Vec3 inSpace(const Arrangement& arrangement, Vec3 own) { return Orientation(arrangement).applied(own); }

Arrangement turnedAbout(const Arrangement& arrangement, Vec3 axis, double degrees) {
    const double size = length(axis);
    if (size < 1e-12) return arrangement;
    const Vec3 k = axis * (1.0 / size);
    const double c = std::cos(radians(degrees)), s = std::sin(radians(degrees));
    // Rodrigues: v turned about k.
    const auto turn = [&](Vec3 v) { return v * c + cross(k, v) * s + k * (dot(k, v) * (1.0 - c)); };
    // The columns of the new orientation: where the panel's own x, y and z now point.
    const Orientation was(arrangement);
    const Vec3 x = turn(was.applied({1, 0, 0})), y = turn(was.applied({0, 1, 0})), z = turn(was.applied({0, 0, 1}));
    // arranged() turns by turn(y) · tilt(x) · roll(z), so the orientation is
    //   [ ct·cr + st·sb·sr   st·sb·cr − ct·sr   st·cb ]
    //   [ cb·sr              cb·cr              −sb   ]
    //   [ ct·sb·sr − st·cr   st·sr + ct·sb·cr   ct·cb ]
    // with t the turn, b the tilt and r the roll.
    Arrangement now = arrangement;
    const double sinTilt = std::clamp(-z.y, -1.0, 1.0);
    now.tilt = twintailor::degrees(std::asin(sinTilt));
    if (std::abs(sinTilt) < 1.0 - 1e-12) {
        now.turn = twintailor::degrees(std::atan2(z.x, z.z));
        now.roll = twintailor::degrees(std::atan2(x.y, y.y));
    } else {
        // Facing straight up or down: turn and roll are the same motion.
        now.roll = 0.0;
        now.turn = twintailor::degrees(sinTilt > 0.0 ? std::atan2(y.x, x.x) : std::atan2(-y.x, x.x));
    }
    return now;
}

Arrangement turnedAbout(const Arrangement& arrangement, Vec3 axis, double degrees, Vec3 through) {
    Arrangement now = turnedAbout(arrangement, axis, degrees);
    now.at = through + Motion{.before = arrangement, .after = now}.turned(arrangement.at - through);
    return now;
}

Vec3 Motion::turned(Vec3 direction) const { return Orientation(after).applied(Orientation(before).undone(direction)); }

Vec3 Motion::operator()(Vec3 point) const { return turned(point - before.at) + after.at; }

std::vector<Vec3> arrangedPanel(const Arrangement& in, const PanelMesh& flat) {
    // A pleated panel is laid as it is worn, its pleats folded under their faces.
    PanelMesh folded;
    std::vector<double> behind(flat.points.size(), 0.0);
    if (!flat.pleats.empty()) {
        folded = flat;
        for (std::size_t i = 0; i < flat.points.size(); ++i) {
            const Laid laid = laidFolded(flat.pleats, flat.points[i]);
            folded.points[i] = laid.at;
            behind[i] = laid.behind * flat.layerGap;
        }
        folded.anchor = laidFolded(flat.pleats, flat.anchor).at;
    }
    const PanelMesh& mesh = flat.pleats.empty() ? flat : folded;
    const Bounds box = bounds(mesh.points).value_or(Bounds{});
    const Vec2 centre = mesh.anchor;
    const double width = box.max.x - box.min.x, height = box.max.y - box.min.y;
    const double wrap = radians(in.wrap);
    const bool bent = std::abs(wrap) > 1e-6 && width > 1e-9;
    std::optional<Rows> rows;
    if (bent && height > 1e-6) rows.emplace(mesh, box);
    if (rows && rows->empty()) rows.reset();
    const double widest = rows ? rows->widest() : width;
    // How far the rows share one upright axis: not at all when barely bent, so
    // that the front stays flat, and wholly when wrapped all the way round.
    const double shared = std::min(1.0, in.wrap * in.wrap / (360.0 * 360.0));
    const Orientation orientation(in);

    std::vector<Vec3> positions;
    positions.reserve(mesh.points.size());
    for (std::size_t i = 0; i < mesh.points.size(); ++i) {
        const Vec2 point = mesh.points[i];
        // Flat, about the panel's anchor; then bent around an upright axis behind it. A panel
        // that tapers gently has each height bent as far round as its widest one. Cloth folded
        // under the face lies behind it, nearer the axis.
        Vec3 p{point.x - centre.x, point.y - centre.y, -behind[i]};
        if (bent) {
            const Row row = rows ? rows->at(point.y) : Row{centre.x, width};
            const double radius = std::max(row.width, 1e-3) / wrap;
            const double axis = radius + (widest / wrap - radius) * shared;  // how far behind the front
            const double angle = (row.middle - centre.x) / axis + (point.x - row.middle) / radius;
            const double round = radius - behind[i];
            p = {round * std::sin(angle), p.y, round * std::cos(angle) - axis};
        }
        positions.push_back(orientation.applied(p) + in.at);
    }
    return positions;
}

Placement arranged(const Document& doc, const ClothMesh& cloth) {
    Placement placement;
    placement.reserve(cloth.panels.size());
    for (const PanelMesh& mesh : cloth.panels) placement.push_back(arrangedPanel(arrangementOf(doc, mesh), mesh));
    return placement;
}

} // namespace twintailor::sim
