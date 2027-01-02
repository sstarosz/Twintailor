#include "twintailor/sim/Layout.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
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
#include "twintailor/core/Units.h"
#include "twintailor/sim/Normals.h"

namespace twintailor::sim {

namespace {

// How an arrangement turns its panel: rolled in its own plane, then tilted
// about its horizontal axis, then turned about the vertical.
class Orientation {
public:
    explicit Orientation(const Arrangement& in)
        : m_cosRoll(std::cos(radians(in.roll))),
          m_sinRoll(std::sin(radians(in.roll))),
          m_cosTilt(std::cos(radians(in.tilt))),
          m_sinTilt(std::sin(radians(in.tilt))),
          m_cosTurn(std::cos(radians(in.turn))),
          m_sinTurn(std::sin(radians(in.turn))) {}

    // Where a direction of the panel's own points in space.
    Vec3 applied(Vec3 p) const {
        p = {p.x * m_cosRoll - p.y * m_sinRoll, p.x * m_sinRoll + p.y * m_cosRoll, p.z};
        p = {p.x, p.y * m_cosTilt - p.z * m_sinTilt, p.y * m_sinTilt + p.z * m_cosTilt};
        return {p.x * m_cosTurn + p.z * m_sinTurn, p.y, -p.x * m_sinTurn + p.z * m_cosTurn};
    }
    // The same undone: turn, tilt and roll back, in the opposite order.
    Vec3 undone(Vec3 p) const {
        p = {p.x * m_cosTurn - p.z * m_sinTurn, p.y, p.x * m_sinTurn + p.z * m_cosTurn};
        p = {p.x, p.y * m_cosTilt + p.z * m_sinTilt, -p.y * m_sinTilt + p.z * m_cosTilt};
        return {p.x * m_cosRoll + p.y * m_sinRoll, -p.x * m_sinRoll + p.y * m_cosRoll, p.z};
    }

private:
    double m_cosRoll, m_sinRoll, m_cosTilt, m_sinTilt, m_cosTurn, m_sinTurn;
};

// Standing upright a step in front of the body, where the table has the spot
// `anchor` of a panel.
Arrangement standingWhereTheTableHasIt(const Panel& panel,
                                       Vec2 anchor) {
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

constexpr double rowEvery = 0.5_cm;  // between the heights a panel is measured at
constexpr double gentle = 1.0;       // cm of width for each cm of height: the most a panel that tapers gently changes by
constexpr double forgiven = 1.0_cm;  // a short stretch may change its width by this much faster, as at a notch

// How wide a panel that tapers gently is, from its lowest point to its highest,
// for bending each height about a radius of its own. A panel whose width changes
// faster, as at a neckline, a sleeve's cap, a slanted edge or round a circle, has
// no rows: bending its narrow part tighter would curl it into whatever it is
// wrapped round.
class Rows {
public:
    Rows(const PanelMesh& mesh,
         const Bounds& box)
        : m_lowest(box.min.y) {
        const std::size_t count = heights(box);
        for (std::size_t k = 0; k < count; ++k) {
            const double at = height(box, k);
            double left = 1e300;
            double right = -1e300;
            for (const EdgeParticles& edge : mesh.edges) {
                for (std::size_t i = 1; i < edge.points.size(); ++i) {
                    const Vec2 a = mesh.points[edge.points[i - 1]];
                    const Vec2 b = mesh.points[edge.points[i]];
                    if ((a.y <= at) == (b.y <= at)) {
                        continue;
                    }
                    const double x = a.x + (at - a.y) / (b.y - a.y) * (b.x - a.x);
                    left = std::min(left, x);
                    right = std::max(right, x);
                }
            }
            if (right < left) {  // no outline here: nothing to measure
                m_rows.clear();
                return;
            }
            m_rows.push_back({(left + right) / 2, right - left});
        }
        // Each row made as wide as a gentle taper from every other row would have it: one
        // that has to be widened by more than is forgiven shows that the panel is not gentle.
        std::vector<Row> eased = m_rows;
        const double most = gentle * m_step;
        for (std::size_t k = 1; k < eased.size(); ++k) {
            eased[k].width = std::max(eased[k].width, eased[k - 1].width - most);
        }
        for (std::size_t k = eased.size() - 1; k > 0; --k) {
            eased[k - 1].width = std::max(eased[k - 1].width, eased[k].width - most);
        }
        for (std::size_t k = 0; k < eased.size(); ++k) {
            if (eased[k].width - m_rows[k].width > forgiven) {
                m_rows.clear();
                return;
            }
        }
        m_rows = std::move(eased);
    }

    // A panel folded with pleats or creases that open widens as fast as they open: it is a cone, narrow
    // where they are shut. Each height is as wide as the panel's box is there folded, as `across` says
    // (`box` as cut), so that a hem a later layer cut on a slant or curved leaves the heights it
    // shortens laid as the rest, not about a middle of their own.
    template <class Across>
    Rows(const Bounds& box,
         const Across& across)
        : m_lowest(box.min.y) {
        const std::size_t count = heights(box);
        for (std::size_t k = 0; k < count; ++k) {
            m_rows.push_back(across(height(box, k)));
        }
    }

    bool empty() const { return m_rows.empty(); }
    double widest() const { return std::ranges::max(m_rows, {}, &Row::width).width; }
    // The row at a height, between the two measured around it.
    Row at(double y) const {
        const double place = std::clamp((y - m_lowest) / m_step, 0.0, static_cast<double>(m_rows.size() - 1));
        const std::size_t below = std::min(static_cast<std::size_t>(place), m_rows.size() - 2);
        const double up = place - static_cast<double>(below);
        const Row a = m_rows[below];
        const Row b = m_rows[below + 1];
        return {a.middle + (b.middle - a.middle) * up, a.width + (b.width - a.width) * up};
    }

private:
    // How many heights a box is measured at, every `rowEvery` or so, and sets the step between them.
    std::size_t heights(const Bounds& box) {
        const double tall = box.max.y - box.min.y;
        const auto count = static_cast<std::size_t>(std::clamp(tall / rowEvery, 1.0, 400.0)) + 1;
        m_step = tall / static_cast<double>(count - 1);
        m_rows.reserve(count);
        return count;
    }
    // The k-th height, just inside the box, so that the lowest and the highest rows cross the sides.
    double height(const Bounds& box,
                  std::size_t k) const {
        return std::clamp(box.min.y + m_step * static_cast<double>(k), box.min.y + 1e-7, box.max.y - 1e-7);
    }

    std::vector<Row> m_rows;
    double m_lowest, m_step = 1.0;
};

// Folded flat onto itself, each flap lies a layer above the one it was turned over, and the flaps beyond it
// with it, so that a skirt of many pleats climbs a layer or two with every one. The floor under a point is
// the lowest cloth within `near` of where it lies, and the floor is eased over three times that, so
// that the cloth between pleats slopes where it climbed in a step: each point is put as high above its
// floor as it was folded above it. `z` is each point's height as folded, `at` where it lies.
void layersLieWhereTheyOverlap(std::span<const Vec2> at,
                               std::span<double> z,
                               double near) {
    near = std::max(near, 0.05);
    const auto cell = [&](Vec2 p) {
        return std::pair{static_cast<long long>(std::floor(p.x / near)), static_cast<long long>(std::floor(p.y / near))};
    };
    const auto key = [](long long x, long long y) { return x * 1000003LL + y; };
    std::unordered_map<long long, std::vector<std::size_t>> grid;
    for (std::size_t i = 0; i < at.size(); ++i) {
        const auto [x, y] = cell(at[i]);
        grid[key(x, y)].push_back(i);
    }
    // Calls `visit(j)` for each point within `reach` of point `i` (a multiple of `near`).
    const auto around = [&](std::size_t i, long long cells, const auto& visit) {
        const auto [cx, cy] = cell(at[i]);
        for (long long dx = -cells; dx <= cells; ++dx) {
            for (long long dy = -cells; dy <= cells; ++dy) {
                const auto found = grid.find(key(cx + dx, cy + dy));
                if (found == grid.end()) {
                    continue;
                }
                for (const std::size_t j : found->second) {
                    visit(j);
                }
            }
        }
    };
    constexpr long long easedOver = 3;
    std::vector<double> floor(z.size());
    for (std::size_t i = 0; i < at.size(); ++i) {
        floor[i] = z[i];
        around(i, 1, [&](std::size_t j) {
            if (z[j] < floor[i] && length(at[j] - at[i]) < near) {
                floor[i] = z[j];
            }
        });
    }
    std::vector<double> lowered(z.size());
    for (std::size_t i = 0; i < at.size(); ++i) {
        double sum = 0.0;
        std::size_t count = 0;
        around(i, easedOver, [&](std::size_t j) {
            if (length(at[j] - at[i]) >= easedOver * near) {
                return;
            }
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
Opened openedAt(const PanelMesh& flat,
                std::span<const CreaseLine> shut,
                const Bounds& box,
                double y) {
    const auto at = [&](std::span<const CreaseLine> creases, double x) { return laidAlongCreases(creases, flat.anchor, {x, y}, 0.0); };
    const Vec3 low = at(shut, box.min.x);
    const Vec3 high = at(shut, box.max.x);
    return {(low.x + high.x) / 2.0, length(high - low), length(at(flat.creases, box.max.x) - at(flat.creases, box.min.x))};
}

// The middle of a panel about an apex: the way from it to the panel's points, on the whole.
std::optional<Fan> fanAbout(const PanelMesh& flat,
                            Vec2 apex) {
    Vec2 sum{};
    for (const Vec2 point : flat.points) {
        if (length(point - apex) > 1e-9) {
            sum = sum + normalized(point - apex);
        }
    }
    if (length(sum) < 1e-9) {
        return std::nullopt;
    }
    return Fan{apex, angleOf(sum)};
}

// A panel with no creases is a fan when it is a piece of a ring: every edge of its outline an arc about one
// point, or a straight side that points at it from outside. The particles of a sewn edge lie on it only within
// a few hundredths of a centimetre, so the centre is taken where two sides meet, which is exact, and found from
// an arc only when there are no two.
std::optional<Fan> ringOf(const PanelMesh& flat) {
    constexpr double near = 0.05_cm;
    const auto at = [&](uint32_t i) { return flat.points[i]; };
    std::vector<std::pair<Vec2, Vec2>> sides;
    std::vector<const EdgeParticles*> arcs;
    for (const EdgeParticles& edge : flat.edges) {
        if (edge.points.size() < 2) {
            continue;
        }
        const Vec2 a = at(edge.points.front());
        const Vec2 b = at(edge.points.back());
        if (length(b - a) < 1e-9) {
            return std::nullopt;
        }
        const Vec2 way = normalized(b - a);
        if (std::ranges::all_of(edge.points, [&](uint32_t i) { return std::abs(cross(way, at(i) - a)) < near; })) {
            sides.emplace_back(a, b);
        } else {
            arcs.push_back(&edge);
        }
    }
    if (arcs.empty()) {
        return std::nullopt;
    }
    std::optional<Vec2> centre;
    for (std::size_t i = 0; i < sides.size() && !centre; ++i) {
        for (std::size_t j = i + 1; j < sides.size() && !centre; ++j) {
            const auto [a, b] = sides[i];
            const auto [c, d] = sides[j];
            const Vec2 way = normalized(b - a);
            const Vec2 otherWay = normalized(d - c);
            if (std::abs(cross(way, otherWay)) > 1e-3) {
                centre = a + way * (cross(c - a, otherWay) / cross(way, otherWay));
            }
        }
    }
    if (!centre) {
        // The circle through the ends and the middle of the longest arc.
        const EdgeParticles& arc = **std::ranges::max_element(arcs, {}, [](const EdgeParticles* edge) { return edge->points.size(); });
        const Vec2 a = at(arc.points.front());
        const Vec2 m = at(arc.points[arc.points.size() / 2]) - a;
        const Vec2 b = at(arc.points.back()) - a;
        const double d = 2.0 * cross(m, b);
        if (std::abs(d) < 1e-9) {
            return std::nullopt;
        }
        centre = a + Vec2{b.y * dot(m, m) - m.y * dot(b, b), m.x * dot(b, b) - b.x * dot(m, m)} * (1.0 / d);
    }
    for (const EdgeParticles* arc : arcs) {
        const auto [low, high] =
            std::ranges::minmax(arc->points | std::views::transform([&](uint32_t i) { return length(at(i) - *centre); }));
        if (high - low > std::max(near, 0.005 * high)) {
            return std::nullopt;
        }
    }
    for (const auto& [a, b] : sides) {
        const Vec2 along = normalized(b - a);
        const double from = dot(*centre - a, along);
        if (std::abs(cross(along, *centre - a)) > std::max(near, 0.005 * length(b - a)) || (from > -near && from < length(b - a) + near)) {
            return std::nullopt;
        }
    }
    return fanAbout(flat, *centre);
}

}  // namespace

std::optional<Fan> fanOf(const PanelMesh& flat) {
    std::vector<const CreaseLine*> across;
    for (const CreaseLine& crease : flat.creases) {
        if (crease.across && length(crease.end - crease.start) > 1e-9) {
            across.push_back(&crease);
        }
    }
    if (across.empty()) {
        return ringOf(flat);
    }
    if (across.size() < 2) {
        return std::nullopt;
    }
    // Where the first meets the one that runs least like it; the rest must pass through there too.
    const Vec2 from = across[0]->start;
    const Vec2 way = normalized(across[0]->end - across[0]->start);
    const CreaseLine* other = across[1];
    for (const CreaseLine* crease : across) {
        if (std::abs(cross(way, normalized(crease->end - crease->start))) > std::abs(cross(way, normalized(other->end - other->start)))) {
            other = crease;
        }
    }
    const Vec2 otherWay = normalized(other->end - other->start);
    if (std::abs(cross(way, otherWay)) < 1e-6) {
        return std::nullopt;  // side by side: they meet nowhere
    }
    const Vec2 apex = from + way * (cross(other->start - from, otherWay) / cross(way, otherWay));
    for (const CreaseLine* crease : across) {
        const Vec2 along = normalized(crease->end - crease->start);
        const double at = dot(apex - crease->start, along);
        if (std::abs(cross(along, apex - crease->start)) > 1e-4 || (at > -1e-6 && at < length(crease->end - crease->start) + 1e-6)) {
            return std::nullopt;
        }
    }
    return fanAbout(flat, apex);
}

Vec3 laidAlongCreases(std::span<const CreaseLine> creases,
                      Vec2 root,
                      Vec2 flat,
                      double gap,
                      const std::optional<Fan>& fan) {
    // The creases between the point and the root, the nearest the root first, each with how far its line is from it.
    struct Between {
        Vec2 from, along;
        bool onLeft;  // the point's side is the left of the line, looking along it
        bool onTheLine;
        double turn;  // radians, the way the point's side turns about the line looking along it
        double lift;
        double fromRoot;
    };
    std::vector<Between> between;
    for (const CreaseLine& crease : creases) {
        const double size = length(crease.end - crease.start);
        if (!crease.across || size < 1e-9) {
            continue;
        }
        const Vec2 along = (crease.end - crease.start) * (1.0 / size);
        // How far to the left of the line a place is, looking along it: across it, or going round the apex of a fan.
        const auto side = [&](Vec2 at) {
            if (!fan) {
                return cross(along, at - crease.start);
            }
            const auto round = [&](Vec2 p) {
                return length(p - fan->apex) > 1e-9 ? std::remainder(angleOf(p - fan->apex) - fan->middle, 2.0 * std::numbers::pi) : 0.0;
            };
            const double outwards = dot(along, crease.start - fan->apex) > 0.0 ? 1.0 : -1.0;
            return (round(at) - round((crease.start + crease.end) * 0.5)) * length(at - fan->apex) * outwards;
        };
        const double rootSide = side(root);
        const double pointSide = side(flat);
        const bool onTheLine = std::abs(pointSide) < 1e-6;
        if (!onTheLine && (pointSide > 0.0) == (rootSide > 0.0) && std::abs(rootSide) > 1e-9) {
            continue;
        }
        if (!onTheLine && std::abs(rootSide) <= 1e-9 && pointSide < 0.0) {
            continue;
        }
        const bool onLeft = onTheLine ? rootSide <= 0.0 : pointSide > 0.0;
        const double angle = crease.angleAt(flat);
        const double turn = radians(angle) * (onLeft ? 1.0 : -1.0);
        between.push_back({crease.start, along, onLeft, onTheLine, turn,
                           std::copysign(gap / 2.0 * std::sin(std::abs(radians(angle)) / 2.0), angle), std::abs(rootSide)});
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
        const double c = std::cos(fold.turn);
        const double s = std::sin(fold.turn);
        v = v * c + cross(direction, v) * s + direction * (dot(direction, v) * (1.0 - c));
        at = axis + v;
    }
    return at;
}

Vec2 onTable(const Panel& panel,
             Vec2 own) {
    return turned(own, panel.angle) + panel.at;
}

Arrangement arrangementOf(const Document& doc,
                          const PanelMesh& mesh) {
    if (!doc.contains(mesh.panel)) {
        return {};
    }
    const Panel& panel = doc.get(mesh.panel);
    if (panel.arrangement.placed) {
        return panel.arrangement;
    }
    return standingWhereTheTableHasIt(panel, mesh.anchor);
}

Arrangement firstPlace(const Panel& panel,
                       const Pattern& outline) {
    if (!bounds(outline)) {
        return {};
    }
    // A panel placed again keeps the anchor it has: the mesh already uses it.
    const Vec2 anchor = anchorOf(panel.arrangement, outline);
    Arrangement place = standingWhereTheTableHasIt(panel, anchor);
    place.placed = true;
    place.anchor = anchor;
    return place;
}

Vec2 anchorOf(const Arrangement& arrangement,
              const Pattern& outline) {
    if (arrangement.anchor) {
        return *arrangement.anchor;
    }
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
    if (image.anchor) {
        image.anchor->x = -image.anchor->x;
    }
    return image;
}

Vec2 anchorAfterChange(const Document& doc,
                       PanelId panel,
                       const Pattern& before,
                       const Pattern& after,
                       Vec2 anchorBefore) {
    // How far each sewn edge's middle moved in the panel's own coordinates.
    struct SewnEdge {
        Vec2 by;
        bool sameLength;
    };
    std::vector<SewnEdge> sewn;
    // An edge that a point, or a dart, divided is still one sewn edge: from where its first piece starts to
    // where its last ends, as long as all its pieces. The pieces are named after it, with the layers that
    // divided it added; its image in a mirror is another edge. They may follow each other either way round the
    // outline, as in a mirrored copy, so the first is the one that is furthest from the end of the one before it.
    struct Run {
        Vec2 middle;
        double length = 0.0;
    };
    const auto runOf = [&doc](const Pattern& pattern, const EdgeRef& edge) {
        const auto pieceOf = [&](const EdgeRef& piece) {
            if (piece.op != edge.op || piece.role != edge.role) {
                return false;
            }
            auto next = edge.via.begin();
            for (const OpId by : piece.via) {
                if (next != edge.via.end() && *next == by) {
                    ++next;
                } else if (doc.contains(by) && std::holds_alternative<Mirror>(doc.get(by))) {
                    return false;
                }
            }
            return next == edge.via.end();
        };
        std::vector<const Edge*> pieces;
        for (const Edge& one : pattern.edges) {
            if (pieceOf(one.name)) {
                pieces.push_back(&one);
            }
        }
        const auto start = [&](std::size_t k) { return pattern.vertices[pieces[k]->start].position; };
        const auto endBefore = [&](std::size_t k) {
            return pattern.vertices[pieces[(k + pieces.size() - 1) % pieces.size()]->end].position;
        };
        const auto first = std::ranges::max(std::views::iota(std::size_t{0}, pieces.size()), {},
                                            [&](std::size_t k) { return twintailor::length(start(k) - endBefore(k)); });
        double length = 0.0;
        for (const Edge* const piece : pieces) {
            length += pattern.length(piece->name);
        }
        return Run{(start(first) + endBefore(first)) * 0.5, length};
    };
    for (const SeamId id : doc.seams()) {
        const Seam& seam = doc.get(id);
        // A seam that sews the panel to itself alone, as a dart's legs, holds it nowhere: its edges go with the panel.
        const auto own = [&](const SeamStretch& stretch) { return stretch.panel == panel; };
        if (std::ranges::all_of(seam.a, own) && std::ranges::all_of(seam.b, own)) {
            continue;
        }
        for (const std::vector<SeamStretch>* side : {&seam.a, &seam.b}) {
            for (const SeamStretch& stretch : *side) {
                if (!(stretch.panel == panel)) {
                    continue;
                }
                for (const SewnPart& part : partsOf(before, stretch)) {
                    const EdgeRef& edge = part.edge.edge;
                    if (!after.contains(edge)) {
                        continue;
                    }
                    const Run was = runOf(before, edge);
                    const Run is = runOf(after, edge);
                    sewn.push_back({is.middle - was.middle, std::abs(is.length - was.length) < 0.01_cm});
                }
            }
        }
    }
    const bool someKeptTheirLength = std::ranges::any_of(sewn, &SewnEdge::sameLength);
    Vec2 by{};
    int counted = 0;
    for (const SewnEdge& m : sewn) {
        if (m.sameLength || !someKeptTheirLength) {
            by = by + m.by;
            ++counted;
        }
    }
    if (counted == 0) {
        // Sewn to nothing: the middle of its box stays where it was.
        const Vec2 from = anchorOf({}, before);
        const Vec2 to = anchorOf({}, after);
        return anchorBefore + to - from;
    }
    return anchorBefore + Vec2{by.x / counted, by.y / counted};
}

Vec3 inSpace(const Arrangement& arrangement,
             Vec3 own) {
    return Orientation(arrangement).applied(own);
}

Arrangement turnedAbout(const Arrangement& arrangement,
                        Vec3 axis,
                        double degrees) {
    const double size = length(axis);
    if (size < 1e-12) {
        return arrangement;
    }
    const Vec3 k = axis * (1.0 / size);
    const double c = std::cos(radians(degrees));
    const double s = std::sin(radians(degrees));
    // Rodrigues: v turned about k.
    const auto turn = [&](Vec3 v) { return v * c + cross(k, v) * s + k * (dot(k, v) * (1.0 - c)); };
    // The columns of the new orientation: where the panel's own x, y and z now point.
    const Orientation was(arrangement);
    const Vec3 x = turn(was.applied({1, 0, 0}));
    const Vec3 y = turn(was.applied({0, 1, 0}));
    const Vec3 z = turn(was.applied({0, 0, 1}));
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

Arrangement turnedAbout(const Arrangement& arrangement,
                        Vec3 axis,
                        double degrees,
                        Vec3 through) {
    Arrangement now = turnedAbout(arrangement, axis, degrees);
    now.at = through + Motion{.before = arrangement, .after = now}.turned(arrangement.at - through);
    return now;
}
Folded foldedAlong(const PanelMesh& flat,
                   std::span<const CreaseLine> creases,
                   const std::optional<Fan>& fan,
                   bool flatOnItself) {
    Folded folded;
    folded.at.reserve(flat.points.size());
    folded.height.reserve(flat.points.size());
    for (const Vec2 point : flat.points) {
        const Vec3 laid = laidAlongCreases(creases, flat.anchor, point, flat.layerGap, fan);
        folded.at.push_back({laid.x, laid.y});
        folded.height.push_back(laid.z);
    }
    // Folds right back lay flat layers on each other: each lies as high above the cloth under it as it was folded.
    if (flatOnItself && !flat.triangles.empty()) {
        // Cloth lies on the same spot within one and a half particles.
        double around = 0.0;
        for (const auto& t : flat.triangles) {
            around += length(flat.points[t[1]] - flat.points[t[0]]);
        }
        layersLieWhereTheyOverlap(folded.at, folded.height, 1.5 * around / static_cast<double>(flat.triangles.size()));
    }
    return folded;
}

Vec3 Motion::turned(Vec3 direction) const { return Orientation(after).applied(Orientation(before).undone(direction)); }

Vec3 Motion::operator()(Vec3 point) const { return turned(point - before.at) + after.at; }

std::vector<Vec3> arrangedPanel(const Arrangement& in,
                                const PanelMesh& given) {
    // Creases laid shut are folded right back here, the way they turn, whatever they are pressed to.
    std::optional<PanelMesh> shutWhereLaid;
    if (std::ranges::any_of(given.creases, &CreaseLine::laidShut)) {
        shutWhereLaid = given;
        for (CreaseLine& crease : shutWhereLaid->creases) {
            if (crease.laidShut) {
                crease.angle = crease.endAngle = std::copysign(180.0, crease.angle != 0.0 ? crease.angle : crease.endAngle);
            }
        }
    }
    const PanelMesh& flat = shutWhereLaid ? *shutWhereLaid : given;
    PanelMesh folded;
    std::vector<double> behind(flat.points.size(), 0.0);
    // A panel with creases across it is laid folded along them, each layer a gap from the last. Creases
    // pressed right back somewhere along their lines but open elsewhere are laid shut all along, and then each
    // height is made as wide as its folds leave it there, so that the cloth starts shut where it is pressed
    // and as wide as it will hang where it is open.
    const bool creased = std::ranges::any_of(flat.creases, &CreaseLine::across);
    bool opening = false;
    std::function<Row(double)> openRow;  // of an opening panel: how wide a height of it is laid, and about where
    std::optional<Fan> fan;
    if (!creased) {
        fan = fanOf(flat);
    }
    if (creased) {
        constexpr double pressedFrom = 160.0_deg;  // a fold turned this far lays the cloth over itself
        const bool right = std::ranges::all_of(flat.creases, [](const CreaseLine& crease) {
            return !crease.across || std::max(std::abs(crease.angle), std::abs(crease.endAngle)) >= pressedFrom;
        });
        opening = right && std::ranges::any_of(flat.creases, [](const CreaseLine& crease) {
                      return crease.across && std::abs(crease.angle - crease.endAngle) > 1e-6;
                  });
        std::vector<CreaseLine> shut = flat.creases;
        if (opening) {
            for (CreaseLine& crease : shut) {
                crease.angle = std::copysign(180.0, std::abs(crease.angle) > std::abs(crease.endAngle) ? crease.angle : crease.endAngle);
                crease.endAngle = crease.angle;
            }
        }
        folded = flat;
        if (!opening) {
            fan = fanOf(flat);
        }
        Folded laid = foldedAlong(flat, shut, fan, right);
        folded.points = std::move(laid.at);
        std::vector<double>& height = laid.height;
        if (opening) {
            const Bounds whole = bounds(flat.points).value_or(Bounds{});
            for (Vec2& point : folded.points) {
                const double y = flat.points[static_cast<std::size_t>(&point - folded.points.data())].y;
                const Opened row = openedAt(flat, shut, whole, y);
                if (row.shut > 1e-6) {
                    point.x = row.middle + (point.x - row.middle) * row.open / row.shut;
                }
            }
            openRow = [&flat, shut, whole](double y) {
                const Opened row = openedAt(flat, shut, whole, y);
                return Row{row.middle, row.open};
            };
        }
        for (std::size_t i = 0; i < height.size(); ++i) {
            behind[i] = -height[i];
        }
    }
    const PanelMesh& mesh = creased ? folded : flat;
    const Bounds box = bounds(mesh.points).value_or(Bounds{});
    Vec2 centre = mesh.anchor;
    const double width = box.max.x - box.min.x;
    const double height = box.max.y - box.min.y;
    const double wrap = radians(in.wrap);
    const bool bent = std::abs(wrap) > 1e-6 && width > 1e-9;
    std::optional<Rows> rows;
    if (opening && height > 1e-6) {
        rows.emplace(bounds(flat.points).value_or(Bounds{}), openRow);
    } else if (bent && height > 1e-6) {
        rows.emplace(mesh, box);
    }
    if (rows && rows->empty()) {
        rows.reset();
    }
    // A panel whose creases open is laid about its own middle at each height, and the anchor gives only
    // the height: where the anchor lies folded depends on how the creases fold.
    const auto middleOf = [&](double y) { return opening && rows ? rows->at(y).middle : centre.x; };
    if (opening) {
        centre.x = box.middle().x;
    }
    const double widest = rows ? rows->widest() : width;
    // How far the rows share one upright axis: not at all when barely bent, so
    // that the front stays flat, and wholly when wrapped all the way round. An
    // opening panel's rows always share it.
    const double shared = opening ? 1.0 : std::min(1.0, in.wrap * in.wrap / (360.0 * 360.0));
    const Orientation orientation(in);

    // A fan, folded, is a piece of a ring, and a piece of a ring goes round an upright axis as a cone without
    // stretching: the wider end further out and each of its arcs level. It can be one when it is bent further
    // round than the folded fan goes round its apex, and is one wholly from half as far again; between, it
    // is laid part of the way from bent like any panel to the cone, so that a wrap that grows moves it evenly.
    // The front of its narrow end is where the arrangement's place is, not its anchor, so that a waist stays
    // where it is round the body when the fan is made longer, wider or fuller.
    struct Cone {
        Vec2 apex, down;                   // of the flat fan: its apex, and the way from there to its middle
        double middle = 0.0, round = 0.0;  // the angle about the apex of the folded fan's middle, and how far round it goes
        double sine = 0.0, nearest = 0.0,
               share = 0.0;  // of the angle between the cone's side and its axis; how far from the apex the narrow end is
    };
    std::optional<Cone> cone;
    if (fan && bent) {
        const auto about = [&](Vec2 p) { return std::remainder(angleOf(p - fan->apex) - fan->middle, 2.0 * std::numbers::pi); };
        double low = 1e300;
        double high = -1e300;
        double nearest = 1e300;
        for (const Vec2 point : mesh.points) {
            if (length(point - fan->apex) < 1e-9) {
                continue;
            }
            low = std::min(low, about(point)), high = std::max(high, about(point));
            nearest = std::min(nearest, length(point - fan->apex));
        }
        if (const double round = high - low; round > 1e-6 && std::abs(wrap) > round) {
            const double middle = fan->middle + (low + high) / 2.0;
            cone = Cone{fan->apex,
                        unitAt(middle),
                        middle,
                        round,
                        round / std::abs(wrap),
                        nearest,
                        std::min(1.0, (std::abs(wrap) - round) / (0.5 * round))};
        }
    }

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
        if (cone) {
            const double out = length(point - cone->apex);
            const double angle =
                std::remainder(angleOf(point - cone->apex) - cone->middle, 2.0 * std::numbers::pi) * std::abs(wrap) / cone->round;
            const double round = out * cone->sine - behind[i];
            const Vec2 level = cone->down * ((out - cone->nearest) * std::sqrt(1.0 - cone->sine * cone->sine)) +
                               leftOf(cone->down) * (round * std::sin(angle));
            const Vec3 onIt{level.x, level.y, (round * std::cos(angle) - cone->nearest * cone->sine) * (wrap > 0.0 ? 1.0 : -1.0)};
            p = p + (onIt - p) * cone->share;
        }
        positions.push_back(orientation.applied(p) + in.at);
    }
    return positions;
}

namespace {

// Away from the body: level, straight out from the upright line through its middle (x = 0, z = 0); up
// over that line.
Vec3 awayFromBody(Vec3 at) {
    const Vec3 level{at.x, 0.0, at.z};
    return length(level) > 1e-9 ? normalized(level) : Vec3{0.0, 1.0, 0.0};
}

// Particles of cloth worn under a panel, found by where they are.
class Underneath {
public:
    explicit Underneath(double cell) : m_cell(cell) {}

    void add(Vec3 at,
             Vec3 out,
             double layerGap,
             double particleDistance) {
        const std::size_t index = m_particles.size();
        m_particles.push_back({at, out, layerGap, particleDistance});
        m_cells[keyOf(cellOf(at))].push_back(static_cast<uint32_t>(index));
    }
    bool empty() const { return m_particles.empty(); }

    // How far `at` lies out from the cloth underneath, along the way that cloth faces, at the particle
    // nearest it of those it lies over (or under) within `reach`: one it lies beside is passed by. With that
    // particle's layer gap. None: it lies over or under none of them.
    struct Over {
        double out = 0.0;
        Vec3 facing;
        double layerGap = 0.0;
    };
    std::optional<Over> over(Vec3 at,
                             double reach) const {
        const std::array<long long, 3> low = cellOf(at - Vec3{reach, reach, reach});
        const std::array<long long, 3> high = cellOf(at + Vec3{reach, reach, reach});
        std::optional<Over> found;
        double nearest = reach * reach;
        for (long long x = low[0]; x <= high[0]; ++x) {
            for (long long y = low[1]; y <= high[1]; ++y) {
                for (long long z = low[2]; z <= high[2]; ++z) {
                    const auto cell = m_cells.find(keyOf({x, y, z}));
                    if (cell == m_cells.end()) {
                        continue;
                    }
                    for (const uint32_t index : cell->second) {
                        const Particle& under = m_particles[index];
                        const Vec3 apart = at - under.at;
                        const double distance = dot(apart, apart);
                        if (distance >= nearest) {
                            continue;
                        }
                        const double out = dot(apart, under.out);
                        if (length(apart - under.out * out) > under.particleDistance) {
                            continue;  // beside it
                        }
                        nearest = distance;
                        found = Over{out, under.out, under.layerGap};
                    }
                }
            }
        }
        return found;
    }

private:
    struct Particle {
        Vec3 at, out;
        double layerGap = 0.0, particleDistance = 0.0;
    };
    std::array<long long, 3> cellOf(Vec3 at) const {
        return {static_cast<long long>(std::floor(at.x / m_cell)), static_cast<long long>(std::floor(at.y / m_cell)),
                static_cast<long long>(std::floor(at.z / m_cell))};
    }
    // Cells within a few metres of the body, each its own key.
    static long long keyOf(std::array<long long, 3> cell) { return ((cell[0] + 4096) * 8192 + (cell[1] + 4096)) * 8192 + (cell[2] + 4096); }

    double m_cell;
    std::vector<Particle> m_particles;
    std::unordered_map<long long, std::vector<uint32_t>> m_cells;
};

// How deep under cloth of a lower wear order a panel's particle may lie and still be taken as worn under
// it: deeper, and it is cloth on the other side of the body.
constexpr double deepestUnder = 15.0_cm;
// How many layer gaps out from the cloth underneath a panel starts: the gap the cloth keeps, and as much
// again for the folds it falls into at the start.
constexpr double layerGapsOut = 2.0;

// How many times the cloth under a panel is looked for again: a particle moved out may lie under other
// cloth then, as a jacket's front moved out of the shirt's front may lie under its collar.
constexpr int lookingAgain = 3;
// How many times a panel's moves are smoothed in a round: each spreads a move one particle further, so
// that the cloth beside a particle that is moved goes with it and the panel keeps its shape nearly.
constexpr int smoothings = 40;

// Particles of a panel joined by a side of a triangle.
std::vector<std::vector<uint32_t>> neighboursOf(const PanelMesh& mesh) {
    std::vector<std::vector<uint32_t>> neighbours(mesh.points.size());
    for (const std::array<uint32_t, 3>& triangle : mesh.triangles) {
        for (std::size_t side = 0; side < 3; ++side) {
            const uint32_t a = triangle[side];
            const uint32_t b = triangle[(side + 1) % 3];
            if (!std::ranges::contains(neighbours[a], b)) {
                neighbours[a].push_back(b);
            }
            if (!std::ranges::contains(neighbours[b], a)) {
                neighbours[b].push_back(a);
            }
        }
    }
    return neighbours;
}

// A panel's particles moved out of the cloth underneath, each as far as it needs to lie `layerGapsOut`
// layer gaps out from that cloth, along the way that cloth faces: a particle over no cloth is moved only
// as its neighbours are. The moves are smoothed over the panel, so its shape is kept nearly, and none is
// longer than deepestUnder and the gap.
void movedOut(std::vector<Vec3>& at,
              const PanelMesh& mesh,
              const Underneath& underneath) {
    // What a particle needs: to be at least `out` along `facing` from where it was arranged.
    struct Need {
        Vec3 facing;
        double out = 0.0;
    };
    const std::vector<std::vector<uint32_t>> neighbours = neighboursOf(mesh);
    std::vector<std::optional<Need>> needs(at.size());
    std::vector<Vec3> moves(at.size());
    std::vector<Vec3> smoothed(at.size());
    double longest = deepestUnder;
    const auto met = [&](std::size_t k) {
        if (!needs[k]) {
            return;
        }
        const double missing = needs[k]->out - dot(moves[k], needs[k]->facing);
        if (missing > 0.0) {
            moves[k] = moves[k] + needs[k]->facing * missing;
        }
    };
    for (int round = 0; round < lookingAgain; ++round) {
        bool more = false;
        for (std::size_t k = 0; k < at.size(); ++k) {
            const std::optional<Underneath::Over> under = underneath.over(at[k] + moves[k], deepestUnder);
            if (!under) {
                continue;
            }
            const double gap = layerGapsOut * std::max(mesh.layerGap, under->layerGap);
            longest = std::max(longest, deepestUnder + gap);
            if (under->out >= gap - 1e-9) {
                continue;
            }
            needs[k] = Need{under->facing, dot(moves[k], under->facing) + gap - under->out};
            more = true;
        }
        if (!more) {
            break;
        }
        for (std::size_t k = 0; k < at.size(); ++k) {
            met(k);
        }
        for (int pass = 0; pass < smoothings; ++pass) {
            for (std::size_t k = 0; k < at.size(); ++k) {
                Vec3 sum = moves[k];
                for (const uint32_t n : neighbours[k]) {
                    sum = sum + moves[n];
                }
                smoothed[k] = sum * (1.0 / static_cast<double>(neighbours[k].size() + 1));
            }
            std::swap(moves, smoothed);
            for (std::size_t k = 0; k < at.size(); ++k) {
                met(k);
            }
        }
        for (Vec3& move : moves) {
            if (length(move) > longest) {
                move = move * (longest / length(move));
            }
        }
    }
    for (std::size_t k = 0; k < at.size(); ++k) {
        at[k] = at[k] + moves[k];
    }
}

// Every panel moved out from the body until it lies outside the cloth of every lower wear order, each
// particle as far as it needs (movedOut), and the panels of one wear order are moved as the panels under
// them are.
void wornOverLowerOrders(std::span<const PanelMesh* const> panels,
                         std::span<const Stitch> stitches,
                         std::span<const int> orders,
                         Placement& placement) {
    std::vector<int> outer(orders.begin(), orders.end());
    std::ranges::sort(outer);
    outer.erase(std::ranges::unique(outer).begin(), outer.end());
    for (std::size_t o = 1; o < outer.size(); ++o) {
        const int order = outer[o];
        const std::vector<std::vector<Vec3>> facing = clothNormals(panels, stitches, {placement.begin(), placement.end()});
        Underneath underneath(5.0_cm);
        for (std::size_t i = 0; i < panels.size(); ++i) {
            if (orders[i] >= order || facing[i].size() != placement[i].size()) {
                continue;
            }
            const PanelMesh& mesh = *panels[i];
            for (std::size_t k = 0; k < placement[i].size(); ++k) {
                // The way out of the cloth: its front, or its back where that faces away from the body. Cloth
                // lying level faces up.
                const Vec3 front = facing[i][k];
                const double level = dot(front, awayFromBody(placement[i][k]));
                const bool outward = std::abs(level) >= 0.2 ? level > 0.0 : front.y >= 0.0;
                underneath.add(placement[i][k], outward ? front : front * -1.0, mesh.layerGap, mesh.particleDistance);
            }
        }
        if (underneath.empty()) {
            continue;
        }
        for (std::size_t i = 0; i < panels.size(); ++i) {
            if (orders[i] == order && !placement[i].empty()) {
                movedOut(placement[i], *panels[i], underneath);
            }
        }
    }
}

}  // namespace

Placement arranged(const Document& doc,
                   const ClothMesh& cloth) {
    std::vector<const PanelMesh*> panels;
    std::vector<Arrangement> arrangements;
    std::vector<int> orders;
    for (const PanelMesh& mesh : cloth.panels) {
        panels.push_back(&mesh);
        arrangements.push_back(arrangementOf(doc, mesh));
        orders.push_back(doc.contains(mesh.panel) ? doc.get(mesh.panel).wearOrder : 0);
    }
    return arranged(panels, arrangements, orders, cloth.stitches);
}

Placement arranged(std::span<const PanelMesh* const> panels,
                   std::span<const Arrangement> arrangements,
                   std::span<const int> wearOrders,
                   std::span<const Stitch> stitches) {
    Placement placement;
    placement.reserve(panels.size());
    for (std::size_t i = 0; i < panels.size(); ++i) {
        placement.push_back(arrangedPanel(arrangements[i], *panels[i]));
    }
    wornOverLowerOrders(panels, stitches, wearOrders, placement);
    return placement;
}

}  // namespace twintailor::sim
