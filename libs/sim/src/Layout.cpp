#include "twintailor/sim/Layout.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <optional>
#include <ranges>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include "Arranging.h"
#include "twintailor/core/Drawing.h"
#include "twintailor/core/Evaluate.h"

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
        const std::size_t count = heights(box);
        for (std::size_t k = 0; k < count; ++k) {
            const double at = height(box, k);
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

    // A panel folded with pleats or creases that open widens as fast as they open: it is a cone, narrow
    // where they are shut. Each height is as wide as the panel's box is there folded, as `across` says
    // (`box` as cut), so that a hem a later layer cut on a slant or curved leaves the heights it
    // shortens laid as the rest, not about a middle of their own.
    template <class Across> Rows(const Bounds& box, const Across& across) : lowest_(box.min.y) {
        const std::size_t count = heights(box);
        for (std::size_t k = 0; k < count; ++k) rows_.push_back(across(height(box, k)));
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
    // How many heights a box is measured at, every `rowEvery` or so, and sets the step between them.
    std::size_t heights(const Bounds& box) {
        const double tall = box.max.y - box.min.y;
        const auto count = static_cast<std::size_t>(std::clamp(tall / rowEvery, 1.0, 400.0)) + 1;
        step_ = tall / static_cast<double>(count - 1);
        rows_.reserve(count);
        return count;
    }
    // The k-th height, just inside the box, so that the lowest and the highest rows cross the sides.
    double height(const Bounds& box, std::size_t k) const {
        return std::clamp(box.min.y + step_ * static_cast<double>(k), box.min.y + 1e-7, box.max.y - 1e-7);
    }

    std::vector<Row> rows_;
    double lowest_, step_ = 1.0;
};

// Folded flat onto itself, each flap lies a layer above the one it was turned over, and the flaps beyond it
// with it, so that a skirt of many pleats climbs a layer or two with every one. The floor under a point is
// the lowest cloth within `near` of where it lies, and the floor is eased over three times that, so
// that the cloth between pleats slopes where it climbed in a step: each point is put as high above its
// floor as it was folded above it. `z` is each point's height as folded, `at` where it lies.
void layersLieWhereTheyOverlap(std::span<const Vec2> at, std::span<double> z, double near) {
    near = std::max(near, 0.05);
    const auto cell = [&](Vec2 p) { return std::pair{static_cast<long long>(std::floor(p.x / near)), static_cast<long long>(std::floor(p.y / near))}; };
    const auto key = [](long long x, long long y) { return x * 1000003LL + y; };
    std::unordered_map<long long, std::vector<std::size_t>> grid;
    for (std::size_t i = 0; i < at.size(); ++i) {
        const auto [x, y] = cell(at[i]);
        grid[key(x, y)].push_back(i);
    }
    // Calls `visit(j)` for each point within `reach` of point `i` (a multiple of `near`).
    const auto around = [&](std::size_t i, long long cells, const auto& visit) {
        const auto [cx, cy] = cell(at[i]);
        for (long long dx = -cells; dx <= cells; ++dx)
            for (long long dy = -cells; dy <= cells; ++dy) {
                const auto found = grid.find(key(cx + dx, cy + dy));
                if (found == grid.end()) continue;
                for (const std::size_t j : found->second) visit(j);
            }
    };
    constexpr long long easedOver = 3;
    std::vector<double> floor(z.size());
    for (std::size_t i = 0; i < at.size(); ++i) {
        floor[i] = z[i];
        around(i, 1, [&](std::size_t j) {
            if (z[j] < floor[i] && length(at[j] - at[i]) < near) floor[i] = z[j];
        });
    }
    std::vector<double> lowered(z.size());
    for (std::size_t i = 0; i < at.size(); ++i) {
        double sum = 0.0;
        std::size_t count = 0;
        around(i, easedOver, [&](std::size_t j) {
            if (length(at[j] - at[i]) >= easedOver * near) return;
            sum += floor[j];
            ++count;
        });
        lowered[i] = z[i] - (count ? sum / static_cast<double>(count) : floor[i]);
    }
    std::ranges::copy(lowered, z.begin());
}

// A height of a panel with creases that open: where the shut layout (`shut`, its creases all right back)
// has the middle of it and how wide it is there, and how wide the creases as they are leave it.
struct Opened {
    double middle, shut, open;
};
Opened openedAt(const PanelMesh& flat, std::span<const CreaseLine> shut, const Bounds& box, double y) {
    const auto at = [&](std::span<const CreaseLine> creases, double x) { return laidAlongCreases(creases, flat.anchor, {x, y}, 0.0); };
    const Vec3 low = at(shut, box.min.x), high = at(shut, box.max.x);
    return {(low.x + high.x) / 2.0, length(high - low), length(at(flat.creases, box.max.x) - at(flat.creases, box.min.x))};
}

} // namespace

Vec3 laidAlongCreases(std::span<const CreaseLine> creases, Vec2 root, Vec2 flat, double gap) {
    // The creases between the point and the root, the nearest the root first, each with how far its line is from it.
    struct Between {
        Vec2 from, along;
        bool onLeft;       // the point's side is the left of the line, looking along it
        bool onTheLine;
        double turn;       // radians, the way the point's side turns about the line looking along it
        double lift;
        double fromRoot;
    };
    std::vector<Between> between;
    for (const CreaseLine& crease : creases) {
        const double size = length(crease.end - crease.start);
        if (!crease.across || size < 1e-9) continue;
        const Vec2 along = (crease.end - crease.start) * (1.0 / size);
        const auto side = [&](Vec2 at) { return cross(along, at - crease.start); };
        const double rootSide = side(root), pointSide = side(flat);
        const bool onTheLine = std::abs(pointSide) < 1e-6;
        if (!onTheLine && (pointSide > 0.0) == (rootSide > 0.0) && std::abs(rootSide) > 1e-9) continue;
        if (!onTheLine && std::abs(rootSide) <= 1e-9 && pointSide < 0.0) continue;
        const bool onLeft = onTheLine ? rootSide <= 0.0 : pointSide > 0.0;
        const double angle = crease.angleAt(flat);
        const double turn = radians(angle) * (onLeft ? 1.0 : -1.0);
        between.push_back({crease.start, along, onLeft, onTheLine, turn, std::copysign(gap / 2.0 * std::sin(std::abs(radians(angle)) / 2.0), angle), std::abs(rootSide)});
    }
    std::ranges::sort(between, {}, &Between::fromRoot);
    Vec3 at{flat.x, flat.y, 0.0};
    // The farthest fold first, so that the nearer ones carry what it has turned.
    for (const Between& fold : between | std::views::reverse) {
        const Vec3 axis{fold.from.x, fold.from.y, fold.lift};
        const Vec3 direction{fold.along.x, fold.along.y, 0.0};
        Vec3 v = at - axis;
        if (fold.onTheLine) {
            at = axis + direction * dot(direction, v);
            continue;
        }
        const double c = std::cos(fold.turn), s = std::sin(fold.turn);
        v = v * c + cross(direction, v) * s + direction * (dot(direction, v) * (1.0 - c));
        at = axis + v;
    }
    return at;
}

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

namespace {

// A wrapped panel with pleats pressed shut, opened to go round a body: how far each height's folds are
// turned, and how wide and about where that leaves it.
struct Fitted {
    double lowest = 0.0, step = 1.0;
    std::vector<double> turned;  // degrees, 180: shut
    std::vector<Row> rows;
    double shutAxis = 0.0;  // how far behind its front the panel's upright axis is with every fold shut

    double place(double y) const { return std::clamp((y - lowest) / step, 0.0, static_cast<double>(rows.size() - 1)); }
    double turnedAt(double y) const {
        const double at = place(y);
        const std::size_t below = std::min(static_cast<std::size_t>(at), rows.size() - 2);
        return turned[below] + (turned[below + 1] - turned[below]) * (at - static_cast<double>(below));
    }
    Row rowAt(double y) const {
        const double at = place(y);
        const std::size_t below = std::min(static_cast<std::size_t>(at), rows.size() - 2);
        const double up = at - static_cast<double>(below);
        return {rows[below].middle + (rows[below + 1].middle - rows[below].middle) * up, rows[below].width + (rows[below + 1].width - rows[below].width) * up};
    }
};

// The creases that run across, each turned `degrees` the way it turns.
void turnAll(std::span<CreaseLine> creases, double degrees) {
    for (CreaseLine& crease : creases) crease.angle = crease.endAngle = std::copysign(degrees, std::abs(crease.angle) > std::abs(crease.endAngle) ? crease.angle : crease.endAngle);
}

// A height of a panel laid with its folds part open, seen from above. Folds that all turn as far lay the
// cloth as stairs, each pleat a step down: the height is measured along the line from its one end to the
// other, about which it is a row of teeth, and across it. The layers are laid with no gap between them, so
// that a height with its folds shut is as wide as the panel laid shut is.
struct Toothed {
    Vec3 low;
    double alongX = 1.0, alongZ = 0.0, wide = 0.0;
    Toothed(std::span<const CreaseLine> creases, const PanelMesh& flat, const Bounds& box, double y) : low(laidAlongCreases(creases, flat.anchor, {box.min.x, y}, 0.0)) {
        const Vec3 high = laidAlongCreases(creases, flat.anchor, {box.max.x, y}, 0.0);
        wide = std::hypot(high.x - low.x, high.z - low.z);
        if (wide > 1e-9) alongX = (high.x - low.x) / wide, alongZ = (high.z - low.z) / wide;
    }
    // How far along the height a laid point is, and how far in front of it.
    Vec2 of(Vec3 laid) const { return {(laid.x - low.x) * alongX + (laid.z - low.z) * alongZ, (laid.z - low.z) * alongX - (laid.x - low.x) * alongZ}; }
};

// Each height of a wrapped panel whose folds are all pressed right back, laid as wide as the body is there:
// its folds shut where the panel folded goes round the body, and opened, all of a height alike, as far as
// it takes to go round it with `clear` to spare, the cloth folded under the panel included. A height is
// never laid narrower than one above it, as a skirt hangs from the hips, nor wider than its cloth, and one
// above a much wider height opens early, so that the cloth leans out gently. The body
// is measured from the upright axis the panel is wrapped round with its folds shut, out to where it ends;
// a height whose axis is outside the body, as between the legs, is laid as the heights above it.
std::optional<Fitted> fittedTo(const Body& body, const Arrangement& in, const PanelMesh& flat, const Bounds& box, double anchorHeight) {
    constexpr double clear = 1.0;      // cm between the body and the cloth nearest it
    constexpr double measured = 0.25;  // cm between the places the body is looked for along a ray
    const double wrap = radians(in.wrap);
    const double tall = box.max.y - box.min.y;
    if (!body.field || std::abs(wrap) < 1e-6 || tall < 1e-6) return std::nullopt;
    std::vector<CreaseLine> creases(flat.creases.begin(), flat.creases.end());
    struct Across {
        double wide, deepest;  // from side to side, and how far under the panel its cloth reaches
    };
    const auto across = [&](double degrees, double y) {
        turnAll(creases, degrees);
        const Toothed teeth(creases, flat, box, y);
        double deepest = 0.0;
        constexpr int places = 96;
        for (int k = 0; k <= places; ++k) deepest = std::max(deepest, -teeth.of(laidAlongCreases(creases, flat.anchor, {box.min.x + (box.max.x - box.min.x) * k / places, y}, 0.0)).y);
        return Across{teeth.wide, deepest};
    };
    Fitted fitted;
    const auto count = static_cast<std::size_t>(std::clamp(tall / rowEvery, 1.0, 400.0)) + 1;
    fitted.lowest = box.min.y, fitted.step = tall / static_cast<double>(count - 1);
    const auto heightOf = [&](std::size_t k) { return std::clamp(box.min.y + fitted.step * static_cast<double>(k), box.min.y + 1e-7, box.max.y - 1e-7); };
    double shutWidest = 0.0;
    for (std::size_t k = 0; k < count; ++k) {
        const Across shut = across(180.0, heightOf(k));
        shutWidest = std::max(shutWidest, shut.wide);
    }
    if (shutWidest < 1e-6) return std::nullopt;
    fitted.shutAxis = shutWidest / wrap;
    const Orientation orientation(in);
    const double flatWide = box.max.x - box.min.x;
    const double furthest = flatWide / std::abs(wrap);
    // How far from the axis the body reaches at a height, the furthest of the ways the panel goes round it.
    const auto bodyRound = [&](double y) {
        const Vec3 axis = orientation.applied({0.0, y - anchorHeight, -fitted.shutAxis}) + in.at;
        if (distanceTo(body, axis) > 0.0) return 0.0;
        double reach = 0.0;
        constexpr int ways = 36;
        for (int w = 0; w <= ways; ++w) {
            const double angle = wrap * (static_cast<double>(w) / ways - 0.5);
            const Vec3 way = orientation.applied(Vec3{std::sin(angle), 0.0, std::cos(angle)} * (wrap > 0.0 ? 1.0 : -1.0));
            double out = 0.0;
            while (out < furthest && distanceTo(body, axis + way * out) <= 0.0) out += measured;
            reach = std::max(reach, out);
        }
        return reach;
    };
    // A height with its folds turned as far as leaves it `wanted` wide, between shut and its cloth laid open.
    struct Opened {
        double degrees;
        Across across;
    };
    const auto opened = [&](double y, double wanted) {
        const Across shut = across(180.0, y);
        if (std::min(wanted, flatWide) <= shut.wide + 1e-6) return Opened{180.0, shut};
        double open = 0.0, closed = 180.0;  // degrees: wider than wanted, narrower
        for (int halving = 0; halving < 24; ++halving) {
            const double middle = (open + closed) / 2.0;
            (across(middle, y).wide > wanted ? open : closed) = middle;
        }
        return Opened{(open + closed) / 2.0, across((open + closed) / 2.0, y)};
    };
    // From the highest in space down, so that a height is as wide as those above it.
    const bool upIsUp = orientation.applied({0.0, 1.0, 0.0}).y >= 0.0;
    fitted.turned.assign(count, 180.0);
    fitted.rows.resize(count);
    double widestAbove = 0.0;
    for (std::size_t n = 0; n < count; ++n) {
        const std::size_t k = upIsUp ? count - 1 - n : n;
        const double y = heightOf(k);
        const double reach = bodyRound(y);
        const Across shut = across(180.0, y);
        Opened laid{180.0, shut};
        // The cloth folded under the panel reaches a different depth with every turn of the folds: a few rounds settle it.
        for (int round = 0; round < 4; ++round) {
            const double needed = reach > 0.0 ? (reach + clear + laid.across.deepest) * std::abs(wrap) : 0.0;
            laid = opened(y, std::max(needed, widestAbove));
            if (laid.degrees >= 180.0) break;
        }
        widestAbove = std::max(widestAbove, laid.across.wide);
        fitted.turned[k] = laid.degrees;
        fitted.rows[k] = {laid.across.wide / 2.0, laid.across.wide};
    }
    // From the lowest up: a height under which the panel is much wider opens before the body asks it to, so
    // that the cloth leans out no more than `leans` and is not stretched from one height to the next.
    constexpr double leans = 0.5;  // cm further from the axis for each cm of height
    for (std::size_t n = 1; n < count; ++n) {
        const std::size_t k = upIsUp ? n : count - 1 - n, below = upIsUp ? n - 1 : count - n;
        const double least = fitted.rows[below].width - leans * std::abs(wrap) * fitted.step;
        if (fitted.rows[k].width >= least - 1e-6) continue;
        const Opened laid = opened(heightOf(k), least);
        fitted.turned[k] = laid.degrees;
        fitted.rows[k] = {laid.across.wide / 2.0, laid.across.wide};
    }
    if (std::ranges::all_of(fitted.turned, [](double degrees) { return degrees >= 180.0 - 1e-9; })) return std::nullopt;
    return fitted;
}

} // namespace

std::vector<Vec3> arrangedPanel(const Arrangement& in, const PanelMesh& flat, const Body& body) {
    PanelMesh folded;
    std::vector<double> behind(flat.points.size(), 0.0);
    // A panel with creases across it is laid folded along them, each layer a gap from the last. Creases
    // pressed right back somewhere along their lines but open elsewhere are laid shut all along, and then each
    // height is made as wide as its folds leave it there, so that the cloth starts shut where it is pressed
    // and as wide as it will hang where it is open.
    const bool creased = std::ranges::any_of(flat.creases, &CreaseLine::across);
    bool opening = false;
    std::function<Row(double)> openRow;  // of an opening panel: how wide a height of it is laid, and about where
    std::optional<Fitted> fitted;
    if (creased) {
        constexpr double pressedFrom = 160.0;  // degrees: a fold turned this far lays the cloth over itself
        const bool right = std::ranges::all_of(flat.creases, [](const CreaseLine& crease) { return !crease.across || std::max(std::abs(crease.angle), std::abs(crease.endAngle)) >= pressedFrom; });
        opening = right && std::ranges::any_of(flat.creases, [](const CreaseLine& crease) { return crease.across && std::abs(crease.angle - crease.endAngle) > 1e-6; });
        std::vector<CreaseLine> shut = flat.creases;
        if (opening)
            for (CreaseLine& crease : shut) {
                crease.angle = std::copysign(180.0, std::abs(crease.angle) > std::abs(crease.endAngle) ? crease.angle : crease.endAngle);
                crease.endAngle = crease.angle;
            }
        folded = flat;
        std::vector<double> height(flat.points.size());
        for (std::size_t i = 0; i < flat.points.size(); ++i) {
            const Vec3 laid = laidAlongCreases(shut, flat.anchor, flat.points[i], flat.layerGap);
            folded.points[i] = {laid.x, laid.y};
            height[i] = laid.z;
        }
        // Folds right back lay flat layers on each other: each lies as high above the cloth under it as it was folded.
        if (right && !flat.triangles.empty()) {
            // Cloth lies on the same spot within one and a half particles.
            double around = 0.0;
            for (const auto& t : flat.triangles) around += length(flat.points[t[1]] - flat.points[t[0]]);
            layersLieWhereTheyOverlap(folded.points, height, 1.5 * around / static_cast<double>(flat.triangles.size()));
        }
        if (opening) {
            const Bounds whole = bounds(flat.points).value_or(Bounds{});
            for (Vec2& point : folded.points) {
                const double y = flat.points[static_cast<std::size_t>(&point - folded.points.data())].y;
                const Opened row = openedAt(flat, shut, whole, y);
                if (row.shut > 1e-6) point.x = row.middle + (point.x - row.middle) * row.open / row.shut;
            }
            openRow = [&flat, shut, whole](double y) {
                const Opened row = openedAt(flat, shut, whole, y);
                return Row{row.middle, row.open};
            };
        }
        // Pressed right back all over and wrapped round a body, each height is opened as far as the body needs.
        const Bounds whole = bounds(flat.points).value_or(Bounds{});
        if (right && !opening) fitted = fittedTo(body, in, flat, whole, flat.anchor.y);
        if (fitted) {
            // Shut, the layers lie a gap above each other. A fold a little open still has them nearer than
            // that beside its line, so they keep the gap until it is `apartFrom` open; then the gap goes
            // little by little, so that no cloth is stretched from one height to the next.
            constexpr double apartFrom = 135.0;  // degrees: turned further, the layers keep their whole gap
            constexpr double besideFrom = 45.0;  // degrees: turned no further, no layer lies on another
            std::vector<CreaseLine> turned = shut;
            for (std::size_t i = 0; i < flat.points.size(); ++i) {
                const double degrees = fitted->turnedAt(flat.points[i].y);
                turnAll(turned, degrees);
                const Vec2 laid = Toothed(turned, flat, whole, flat.points[i].y).of(laidAlongCreases(turned, flat.anchor, flat.points[i], 0.0));
                folded.points[i] = {laid.x, flat.points[i].y};
                const double open = std::clamp((apartFrom - degrees) / (apartFrom - besideFrom), 0.0, 1.0);
                height[i] = laid.y + height[i] * (1.0 - open);
            }
            openRow = [&fitted](double y) { return fitted->rowAt(y); };
        }
        for (std::size_t i = 0; i < height.size(); ++i) behind[i] = -height[i];
    }
    // Laid about its own middle at each height, each as wide as its folds leave it.
    const bool byRows = opening || fitted.has_value();
    const PanelMesh& mesh = creased ? folded : flat;
    const Bounds box = bounds(mesh.points).value_or(Bounds{});
    Vec2 centre = mesh.anchor;
    const double width = box.max.x - box.min.x, height = box.max.y - box.min.y;
    const double wrap = radians(in.wrap);
    const bool bent = std::abs(wrap) > 1e-6 && width > 1e-9;
    std::optional<Rows> rows;
    if (byRows && height > 1e-6) rows.emplace(bounds(flat.points).value_or(Bounds{}), openRow);
    else if (bent && height > 1e-6) rows.emplace(mesh, box);
    if (rows && rows->empty()) rows.reset();
    // A panel whose creases open is laid about its own middle at each height, and the anchor gives only
    // the height: where the anchor lies folded depends on how the creases fold.
    const auto middleOf = [&](double y) { return byRows && rows ? rows->at(y).middle : centre.x; };
    if (byRows) centre.x = box.middle().x;
    const double widest = rows ? rows->widest() : width;
    // How far the rows share one upright axis: not at all when barely bent, so
    // that the front stays flat, and wholly when wrapped all the way round. An
    // opening panel's rows always share it.
    const double shared = byRows ? 1.0 : std::min(1.0, in.wrap * in.wrap / (360.0 * 360.0));
    const Orientation orientation(in);

    std::vector<Vec3> positions;
    positions.reserve(mesh.points.size());
    for (std::size_t i = 0; i < mesh.points.size(); ++i) {
        const Vec2 point = mesh.points[i];
        // Flat, about the panel's anchor; then bent around an upright axis behind it. A panel
        // that tapers gently has each height bent as far round as its widest one. Cloth folded
        // under the face lies behind it, nearer the axis.
        Vec3 p{point.x - middleOf(point.y), point.y - centre.y, -behind[i]};
        if (bent) {
            const Row row = rows ? rows->at(point.y) : Row{centre.x, width};
            const double radius = std::max(row.width, 1e-3) / wrap;
            const double axis = radius + (widest / wrap - radius) * shared;  // how far behind the front
            const double angle = (row.middle - middleOf(point.y)) / axis + (point.x - row.middle) / radius;
            const double round = radius - behind[i];
            // A panel opened round a body keeps the upright axis it has shut: it widens about it, not backwards.
            p = {round * std::sin(angle), p.y, round * std::cos(angle) - (fitted ? fitted->shutAxis : axis)};
        }
        positions.push_back(orientation.applied(p) + in.at);
    }
    return positions;
}

Placement arranged(const Document& doc, const ClothMesh& cloth, const Body& body) {
    Placement placement;
    placement.reserve(cloth.panels.size());
    for (const PanelMesh& mesh : cloth.panels) placement.push_back(arrangedPanel(arrangementOf(doc, mesh), mesh, body));
    return placement;
}

} // namespace twintailor::sim
