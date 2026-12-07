#include "twintailor/sim/Layout.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <numbers>
#include <optional>
#include <ranges>
#include <span>
#include <tuple>
#include <unordered_map>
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

// One height of a panel with upright creases that open, as it hangs: each strip between two creases keeps
// its width and is turned as far as the creases before it turn it, and the whole is turned back by as much as
// one pleat leads away, so that the row runs straight across. Where a fold is turned more than a right angle
// the layers lie on one another, and it steps over by their thickness, wholly where it is shut.
// `x` across the row, its middle at 0; `y` towards the front.
class OpenedRow {
public:
    OpenedRow(const PanelMesh& flat, const Bounds& box, double y) {
        struct Fold {
            double at, turn;
        };
        std::vector<Fold> folds;
        for (const CreaseLine& crease : flat.creases) {
            if (!crease.across) continue;
            const double x = crease.start.x + (crease.end.x - crease.start.x) * (y - crease.start.y) / (crease.end.y - crease.start.y);
            folds.push_back({x, radians(crease.angleAt({x, y}))});
        }
        std::ranges::sort(folds, {}, &Fold::at);
        // Strip k lies between cut k and cut k + 1, heading `heading[k]`; at cut k + 1 the cloth steps a layer over.
        cuts_.push_back(std::min(box.min.x, folds.front().at));
        std::vector<double> heading{0.0};
        std::vector<Vec2> step;
        for (const Fold& fold : folds) {
            const double lying = std::clamp(std::abs(fold.turn) / (std::numbers::pi / 2.0) - 1.0, 0.0, 1.0);
            const double lift = std::copysign(lying * flat.layerGap / 2.0 * std::sin(std::abs(fold.turn) / 2.0), fold.turn);
            step.push_back(turned({lift * std::sin(fold.turn), lift * (1.0 - std::cos(fold.turn))}, twintailor::degrees(heading.back())));
            cuts_.push_back(fold.at);
            heading.push_back(heading.back() + fold.turn);
        }
        cuts_.push_back(std::max(box.max.x, folds.back().at));
        // How wide one pleat is flat: from a crease to the next but one, the middle one of those.
        std::vector<double> spans;
        for (std::size_t k = 2; k < folds.size(); ++k) spans.push_back(folds[k].at - folds[k - 2].at);
        std::ranges::sort(spans);
        const double lo = cuts_.front(), hi = cuts_.back();
        const double pleat = spans.empty() ? hi - lo : std::min(spans[spans.size() / 2], hi - lo);
        // The way the cloth leads within half a pleat either side of `about`, its strips and its steps.
        const auto leads = [&](double about) {
            const double from = std::clamp(about - pleat / 2.0, lo, hi - pleat), to = from + pleat;
            Vec2 sum{};
            for (std::size_t k = 0; k + 1 < cuts_.size(); ++k) {
                const double within = std::min(to, cuts_[k + 1]) - std::max(from, cuts_[k]);
                if (within > 0.0) sum = sum + Vec2{std::cos(heading[k]), std::sin(heading[k])} * within;
            }
            for (std::size_t k = 0; k < step.size(); ++k) {
                const double at = cuts_[k + 1];
                const bool onAnEnd = std::abs(at - from) < 1e-6 || std::abs(at - to) < 1e-6;
                if (onAnEnd) sum = sum + step[k] * 0.5;
                else if (at > from && at < to) sum = sum + step[k];
            }
            return std::atan2(sum.y, sum.x);
        };
        Vec2 at{};
        for (std::size_t k = 0; k + 1 < cuts_.size(); ++k) {
            const double away = leads((cuts_[k] + cuts_[k + 1]) / 2.0);
            from_.push_back(at);
            at = at + Vec2{std::cos(heading[k] - away), std::sin(heading[k] - away)} * (cuts_[k + 1] - cuts_[k]);
            to_.push_back(at);
            if (k < step.size()) at = at + turned(step[k], twintailor::degrees(-away));
        }
        const double middle = at.x / 2.0;
        double front = 0.0;
        for (std::size_t k = 0; k < from_.size(); ++k) front += (from_[k].y + to_[k].y) / 2.0 * (cuts_[k + 1] - cuts_[k]) / (hi - lo);
        for (std::vector<Vec2>* ends : {&from_, &to_})
            for (Vec2& end : *ends) end = end - Vec2{middle, front};
        width_ = std::abs(at.x);
    }

    double width() const { return width_; }
    // Where the point `x` across the flat panel is. One on a crease lies between the two layers it joins.
    Vec2 at(double x) const {
        std::size_t k = 0;
        while (k + 2 < cuts_.size() && x > cuts_[k + 1] + 1e-6) ++k;
        if (k + 2 < cuts_.size() && std::abs(x - cuts_[k + 1]) <= 1e-6) return (to_[k] + from_[k + 1]) * 0.5;
        const double span = cuts_[k + 1] - cuts_[k];
        return span > 1e-9 ? from_[k] + (to_[k] - from_[k]) * ((x - cuts_[k]) / span) : from_[k];
    }

private:
    std::vector<double> cuts_;
    std::vector<Vec2> from_, to_;
    double width_ = 0.0;
};

} // namespace

PleatHere pleatHere(const Pleat& pleat, Vec2 point) {
    if (length(pleat.end - pleat.start) < 1e-9) return {};
    const Vec2 along = normalized(pleat.end - pleat.start);
    const Vec2 inward = leftOf(along) * (dot(leftOf(along), pleat.farStart - pleat.start) < 0.0 ? -1.0 : 1.0);
    const double down = dot(point - pleat.start, inward), hipDown = dot(pleat.hipStart - pleat.start, inward);
    const double share = hipDown > 1e-9 ? std::clamp(down / hipDown, 0.0, 1.0) : 1.0;  // of the way to the hip line
    const Vec2 from = pleat.start + (pleat.hipStart - pleat.start) * share, to = pleat.end + (pleat.hipEnd - pleat.end) * share;
    const double sewn = hipDown > 1e-9 ? hipDown : std::min(sewnAtTheEdge, dot(pleat.farStart - pleat.start, inward));
    return {along, dot(to - from, along), dot(point - from, along), down, sewn};
}

PressedFold pressedFold(double depth, double pressed) {
    PressedFold fold;
    fold.layer = std::clamp(pressed, 0.0, std::max(depth, 0.0));
    // A turn is a round of `radius` with the cloth straight between its two quarters: as much cloth as
    // the pleat has for it.
    constexpr double roundMore = std::numbers::pi - 2.0;  // what a half round takes more than going straight across
    fold.radius = std::clamp((depth - fold.layer) / roundMore, 0.0, fold.layer / 2.0);
    fold.turn = fold.layer + roundMore * fold.radius;
    fold.flat = std::max(depth - fold.turn, 0.0);
    return fold;
}

Vec2 acrossPressed(const PressedFold& fold, double fromFold) {
    // `along` a turn: how far it stands out past where it starts and how far down it has come.
    const double r = fold.radius, straight = fold.layer - 2.0 * r, quarter = std::numbers::pi / 2.0 * r;
    const auto round = [&](double along) -> Vec2 {
        if (along < quarter) return {r * std::sin(along / r), r * (1.0 - std::cos(along / r))};
        if (along < quarter + straight || r <= 0.0) return {r, r + std::min(along - quarter, straight)};
        const double angle = std::min((along - quarter - straight) / r, std::numbers::pi / 2.0);
        return {r * std::cos(angle), r + straight + r * std::sin(angle)};
    };
    double s = std::max(fromFold, 0.0);
    if (s < fold.turn) {
        const Vec2 at = round(s);
        return {at.x, -at.y};
    }
    s -= fold.turn;
    if (s < fold.flat) return {-s, -fold.layer};
    s -= fold.flat;
    if (s < fold.turn) {
        const Vec2 at = round(s);
        return {-fold.flat - at.x, -fold.layer - at.y};
    }
    s -= fold.turn;
    return {-fold.flat + std::min(s, fold.flat), -2.0 * fold.layer};
}

Laid laidFolded(std::span<const Pleat> pleats, Vec2 flat, double pressed) {
    Laid laid{flat};
    for (const Pleat& pleat : pleats | std::views::reverse) {
        const PleatHere here = pleatHere(pleat, laid.at);
        const Vec2 along = here.along;
        const double wide = here.wide, u = here.from;
        if (wide < 1e-9 || u <= 0.0) continue;
        if (u >= wide) {
            laid.at = laid.at - along * wide;
            continue;
        }
        // Across the pleat, as if its fold were at its start: along it and behind the face (negative). Its turns are
        // as round as they are shown, where its layers lie shownLayer apart at least (Cloth::show), and as deep
        // behind the face as the cloth is thick.
        const double fromFold = pleat.foldAtStart ? u : wide - u;
        const double shown = std::max(shownLayer, pressed);
        const Vec2 across = acrossPressed(pressedFold(wide / 2.0, shown), fromFold);
        const double worn = pleat.foldAtStart ? across.x : -across.x;
        laid.at = laid.at - along * (u - worn);
        laid.behind -= across.y * pressed / shown;
    }
    return laid;
}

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

std::vector<Vec3> arrangedPanel(const Arrangement& in, const PanelMesh& flat) {
    // A pleated panel is laid as it is worn, its pleats pressed at the pleated edge and opening across.
    const bool pleated = !flat.pleats.empty();
    PanelMesh folded;
    std::vector<double> behind(flat.points.size(), 0.0);
    if (pleated) {
        folded = flat;
        for (std::size_t i = 0; i < flat.points.size(); ++i) {
            const Laid laid = laidFolded(flat.pleats, flat.points[i], flat.thickness);
            folded.points[i] = laid.at;
            behind[i] = laid.behind;
        }
        folded.anchor = laidFolded(flat.pleats, flat.anchor, flat.thickness).at;
    }
    // A panel with creases across it is laid folded along them, each layer a gap from the last. Upright
    // creases pressed right back somewhere along their lines but open elsewhere are laid height by height
    // (OpenedRow), each turned as far as it is turned there, so that the cloth starts shut where it is pressed,
    // as wide as it will hang where it is open, and nowhere stretched to get there.
    const bool creased = !pleated && std::ranges::any_of(flat.creases, &CreaseLine::across);
    bool opening = false;
    std::function<Row(double)> openRow;  // of an opening panel: how wide a height of it is laid, and about where
    if (creased) {
        constexpr double pressedFrom = 160.0;  // degrees: a fold turned this far lays the cloth over itself
        const bool right = std::ranges::all_of(flat.creases, [](const CreaseLine& crease) { return !crease.across || std::max(std::abs(crease.angle), std::abs(crease.endAngle)) >= pressedFrom; });
        const auto upright = [](const CreaseLine& crease) { return !crease.across || std::abs(crease.end.y - crease.start.y) > std::abs(crease.end.x - crease.start.x); };
        opening = right && std::ranges::all_of(flat.creases, upright) &&
                  std::ranges::any_of(flat.creases, [](const CreaseLine& crease) { return crease.across && std::abs(crease.angle - crease.endAngle) > 1e-6; });
        folded = flat;
        std::vector<double> height(flat.points.size());
        const Bounds whole = bounds(flat.points).value_or(Bounds{});
        std::map<double, OpenedRow> rowsAt;  // many particles share a height
        for (std::size_t i = 0; i < flat.points.size(); ++i) {
            if (opening) {
                const double y = flat.points[i].y;
                const auto row = rowsAt.try_emplace(y, flat, whole, y).first;
                const Vec2 laid = row->second.at(flat.points[i].x);
                folded.points[i] = {laid.x, flat.points[i].y};
                height[i] = laid.y;
            } else {
                const Vec3 laid = laidAlongCreases(flat.creases, flat.anchor, flat.points[i], flat.layerGap);
                folded.points[i] = {laid.x, laid.y};
                height[i] = laid.z;
            }
        }
        // Folds right back lay flat layers on each other: each lies as high above the cloth under it as it was folded.
        if (right && !opening && !flat.triangles.empty()) {
            // Cloth lies on the same spot within one and a half particles.
            double around = 0.0;
            for (const auto& t : flat.triangles) around += length(flat.points[t[1]] - flat.points[t[0]]);
            layersLieWhereTheyOverlap(folded.points, height, 1.5 * around / static_cast<double>(flat.triangles.size()));
        }
        if (opening) openRow = [&flat, whole](double y) { return Row{0.0, OpenedRow(flat, whole, y).width()}; };
        for (std::size_t i = 0; i < height.size(); ++i) behind[i] = -height[i];
    }
    const PanelMesh& mesh = pleated || creased ? folded : flat;
    const Bounds box = bounds(mesh.points).value_or(Bounds{});
    Vec2 centre = mesh.anchor;
    const double width = box.max.x - box.min.x, height = box.max.y - box.min.y;
    const double wrap = radians(in.wrap);
    const bool bent = std::abs(wrap) > 1e-6 && width > 1e-9;
    std::optional<Rows> rows;
    if (pleated && height > 1e-6)
        rows.emplace(bounds(flat.points).value_or(Bounds{}), [&](double y) {
            const Bounds cut = bounds(flat.points).value_or(Bounds{});
            const double left = laidFolded(flat.pleats, {cut.min.x, y}, flat.thickness).at.x, right = laidFolded(flat.pleats, {cut.max.x, y}, flat.thickness).at.x;
            return Row{(left + right) / 2, std::abs(right - left)};
        });
    else if (opening && height > 1e-6) rows.emplace(bounds(flat.points).value_or(Bounds{}), openRow);
    else if (bent && height > 1e-6) rows.emplace(mesh, box);
    if (rows && rows->empty()) rows.reset();
    // A pleated panel's pleats open to both sides evenly: each height of it is laid about its own
    // middle, and the anchor gives only the height. Where the anchor lies worn depends on how the
    // pleats fold, so it would put the panel off its middle.
    const auto middleOf = [&](double y) { return (pleated || opening) && rows ? rows->at(y).middle : centre.x; };
    if (pleated || opening) centre.x = box.middle().x;
    const double widest = rows ? rows->widest() : width;
    // How far the rows share one upright axis: not at all when barely bent, so
    // that the front stays flat, and wholly when wrapped all the way round. A
    // pleated panel's rows always share it: a skirt goes round the body at every
    // height, narrow at the waist and wide at the hips.
    const double shared = pleated || opening ? 1.0 : std::min(1.0, in.wrap * in.wrap / (360.0 * 360.0));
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
            p = {round * std::sin(angle), p.y, round * std::cos(angle) - axis};
        }
        positions.push_back(orientation.applied(p) + in.at);
    }
    return positions;
}

namespace {

// A skirt pleated along its top and sewn by it to a band that goes round starts hung from that band, however it was
// placed itself, so that it drapes the same from anywhere. At the top it is as the band; from the hip line down it
// goes round a little wider than it will hang, its seam open, and comes in as it falls. Much wider, or exactly as
// wide, and the layers under its pleats crumple more as they come together. The band goes
// round when its Wrap is most of a circle and it stands upright. Nothing is changed for a panel that is not so sewn.
void hangFromTheBand(const Document& doc, const ClothMesh& cloth, std::size_t skirtIndex, Placement& placed) {
    constexpr double goesRound = 270.0;     // degrees of Wrap
    constexpr double upright = 0.9;         // how much of the band's up is up: about 25 degrees of lean at most
    constexpr double clearOfTheBody = 1.05;  // how much wider than it will hang it starts
    constexpr double hipsBelow = 18.0;      // cm: where a skirt with no hip line is widest
    constexpr double agreeing = 0.8;        // of the stitches on where round the band the skirt is: less, and they cross

    const PanelMesh& skirt = cloth.panels[skirtIndex];
    if (skirt.pleats.empty()) return;
    const double top = skirt.pleats.front().start.y;
    for (const Pleat& pleat : skirt.pleats)
        if (std::abs(pleat.start.y - top) > 1e-6 || std::abs(pleat.end.y - top) > 1e-6 || pleat.farStart.y > top) return;

    struct Sewn {
        uint32_t point = 0;  // of the skirt's top
        Vec3 to;             // where the band has the particle it is sewn to
    };
    std::vector<Sewn> waist;
    std::vector<uint32_t> bands;
    for (const Stitch& stitch : cloth.stitches)
        for (const auto& [mine, point, other, theirs] : {std::tuple{stitch.panelA, stitch.pointA, stitch.panelB, stitch.pointB},
                                                         std::tuple{stitch.panelB, stitch.pointB, stitch.panelA, stitch.pointA}}) {
            if (mine != skirtIndex || std::abs(skirt.points[point].y - top) > 1e-6 || !cloth.panels[other].pleats.empty()) continue;
            const Arrangement band = arrangementOf(doc, cloth.panels[other]);
            if (!band.placed || band.wrap < goesRound || std::abs(Orientation(band).applied({0.0, 1.0, 0.0}).y) < upright) continue;
            waist.push_back({point, placed[other][theirs]});
            if (!std::ranges::contains(bands, other)) bands.push_back(other);
        }
    if (waist.size() < 3) return;

    Vec3 middle{};  // the band's, which it goes round
    double particles = 0.0;
    for (const uint32_t band : bands)
        for (const Vec3& at : placed[band]) middle = middle + at, particles += 1.0;
    middle = middle * (1.0 / particles);

    const std::vector<Vec3> flat = arrangedPanel(Arrangement{.placed = true}, skirt);  // pleats pressed: x across, z behind the face
    const auto many = static_cast<double>(waist.size());
    double radius = 0.0, height = 0.0, across = 0.0;  // of the waist as the band has it, and where its middle is across the skirt
    for (const Sewn& sewn : waist) {
        radius += std::hypot(sewn.to.x - middle.x, sewn.to.z - middle.z) / many;
        height += sewn.to.y / many;
        across += flat[sewn.point].x / many;
    }
    if (radius < 1e-6) return;
    double sine = 0.0, cosine = 0.0;  // of how far round the band the skirt's middle is, as each stitch has it
    for (const Sewn& sewn : waist) {
        const double round = std::atan2(sewn.to.x - middle.x, sewn.to.z - middle.z) - (flat[sewn.point].x - across) / radius;
        sine += std::sin(round) / many;
        cosine += std::cos(round) / many;
    }
    if (std::hypot(sine, cosine) < agreeing) return;
    const double turn = std::atan2(sine, cosine);

    // How much wider it is worn from its hip line down than at the top, as its pleats' lines say, which every piece
    // cut from one panel has alike: from the first pleat to the last, less what the pleats between hide.
    const auto shows = [&](Vec2 Pleat::*start, Vec2 Pleat::*end) {
        const auto [first, last] = std::ranges::minmax(skirt.pleats, {}, [&](const Pleat& pleat) { return (pleat.*start).x; });
        double hidden = 0.0;
        for (const Pleat& pleat : skirt.pleats) hidden += std::abs((pleat.*end).x - (pleat.*start).x);
        return (last.*start).x - (first.*start).x - (hidden - std::abs((last.*end).x - (last.*start).x));
    };
    const double atTheTop = shows(&Pleat::start, &Pleat::end), atTheHip = shows(&Pleat::hipStart, &Pleat::hipEnd);
    const double wider = atTheTop > 1.0 ? std::max(1.0, atTheHip / atTheTop) : 1.0;
    const double hipDown = top - skirt.pleats.front().hipStart.y;
    const double reach = hipDown > 1e-6 ? hipDown : hipsBelow;
    const double widest = clearOfTheBody * radius * wider;
    for (std::size_t i = 0; i < skirt.points.size(); ++i) {
        const double down = top - skirt.points[i].y;
        const double here = radius + (widest - radius) * std::clamp(down / reach, 0.0, 1.0);
        const double angle = turn + (flat[i].x - across) / here, out = here + flat[i].z;
        placed[skirtIndex][i] = {middle.x + out * std::sin(angle), height - down, middle.z + out * std::cos(angle)};
    }
}

} // namespace

Placement arranged(const Document& doc, const ClothMesh& cloth) {
    Placement placement;
    placement.reserve(cloth.panels.size());
    for (const PanelMesh& mesh : cloth.panels) placement.push_back(arrangedPanel(arrangementOf(doc, mesh), mesh));
    for (std::size_t i = 0; i < cloth.panels.size(); ++i) hangFromTheBand(doc, cloth, i, placement);
    return placement;
}

Placement standInTheFolds(const ClothMesh& cloth, Placement positions) {
    for (std::size_t i = 0; i < cloth.panels.size() && i < positions.size(); ++i) {
        std::vector<Vec3>& at = positions[i];
        if (at.size() != cloth.panels[i].points.size()) continue;
        for (const PanelMesh::InTheFold& in : cloth.panels[i].inTheFolds) {
            const Vec3 fold = at[in.fold[0]] + (at[in.fold[1]] - at[in.fold[0]]) * in.foldShare;
            const Vec3 out = at[in.out[0]] + (at[in.out[1]] - at[in.out[0]]) * in.outShare;
            at[in.point] = fold + (out - fold) * in.deep;
        }
    }
    return positions;
}

} // namespace twintailor::sim
