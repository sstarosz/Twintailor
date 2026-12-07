#include "twintailor/sim/Cloth.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <limits>
#include <numbers>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <utility>
#include <vector>

#include "Arranging.h"
#include "ClothShared.h"

namespace twintailor::sim {

namespace {

// cm: how near a side of its panel the cloth hidden in a pressed pleat may lie. The panel sewn to that
// side bends in behind the face there; at a sharp seam it is a few millimetres behind it within one.
constexpr double clearOfTheSide = 1.0;

// How far a pressed pleat has risen to its layers as the cloth is shown, `down` from the pleated edge, where
// it lies flat: 0 there, 1 from flatAtTheEdge on, smoothly in between.
constexpr double risen(double down) {
    const double flat = std::clamp(down / flatAtTheEdge, 0.0, 1.0);
    return flat * flat * (3.0 - 2.0 * flat);
}

// Whether each of a point's numbers is one.
bool somewhere(const Vec3& point) { return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z); }

// Whether a panel has pleats fitted to the hips by a hip line, which are pressed.
bool pressedPleats(const PanelMesh& panel) {
    return std::ranges::any_of(panel.pleats, [](const Pleat& pleat) { return pleatHere(pleat, pleat.start).fitted; });
}

// Where a point of a panel with pleats that open lies with all of them shut: what is next to it on the cloth
// that shows is next to it here, at every height alike.
Vec2 shut(const PanelMesh& panel, Vec2 point) {
    for (const Pleat& pleat : panel.pleats | std::views::reverse) {
        const PleatHere here = pleatHere(pleat, point);
        point = point - here.along * std::clamp(here.from, 0.0, here.wide);
    }
    return point;
}

// Triangles that join the two lines of each pleat that opens, the visible fold and where the cloth comes out,
// particle by particle from the pleated edge down: no cloth of their own, but what the cloth hidden between
// the lines does for the cloth that shows.
struct Across {
    std::array<uint32_t, 3> corners;
    std::size_t pleat;
};
std::vector<Across> acrossTheOpening(const PanelMesh& panel) {
    std::vector<Across> joins;
    for (std::size_t k = 0; k < panel.pleats.size(); ++k) {
        const Pleat& pleat = panel.pleats[k];
        if (pleat.opens <= 0.0) continue;
        std::array<std::vector<std::pair<double, uint32_t>>, 2> lines;  // down from the edge, and the particle
        for (uint32_t i = 0; i < panel.points.size(); ++i) {
            const PleatHere here = pleatHere(pleat, panel.points[i]);
            if (panel.pressedIn[i] || here.down < -onALine || here.down > here.reach + onALine) continue;
            if (std::abs(here.from) <= onALine) lines[0].emplace_back(here.down, i);
            else if (std::abs(here.from - here.wide) <= onALine) lines[1].emplace_back(here.down, i);
        }
        if (lines[0].empty() || lines[1].empty()) continue;
        for (auto& line : lines) std::ranges::sort(line);
        std::size_t a = 0, b = 0;
        while (a + 1 < lines[0].size() || b + 1 < lines[1].size()) {
            const bool alongA = b + 1 >= lines[1].size() || (a + 1 < lines[0].size() && lines[0][a + 1].first <= lines[1][b + 1].first);
            joins.push_back({{lines[0][a].second, lines[1][b].second, alongA ? lines[0][a + 1].second : lines[1][b + 1].second}, k});
            ++(alongA ? a : b);
        }
    }
    return joins;
}

// Whether the straight way between two points of the flat panel crosses cloth of a
// pressed pleat, which is folded away between them.
bool crosses(const Pleat& pleat, Vec2 a, Vec2 b) {
    const PleatHere atA = pleatHere(pleat, a), atB = pleatHere(pleat, b);
    if (!atA.held()) return false;
    const double low = std::min(atA.from, atB.from), high = std::max(atA.from, atB.from);
    return low < std::min(atA.wide, atB.wide) - onALine && high > onALine;
}

// How far a point is from a triangle, and its share of each corner: inside, the
// shares of where it is; outside, of where it would be with the triangle carried on
// past its sides, some below nothing then.
struct Nearest {
    double off = 0.0;
    std::array<double, 3> share{};
};
Nearest nearestIn(Vec2 p, Vec2 a, Vec2 b, Vec2 c) {
    const double whole = cross(b - a, c - a);
    if (std::abs(whole) < 1e-12) return {1e300, {}};
    Nearest near{0.0, {cross(b - p, c - p) / whole, cross(c - p, a - p) / whole, 0.0}};
    near.share[2] = 1.0 - near.share[0] - near.share[1];
    if (std::ranges::all_of(near.share, [](double x) { return x >= 0.0; })) return near;
    // Outside: how far from its nearest side.
    near.off = 1e300;
    const std::array<Vec2, 3> corner{a, b, c};
    for (int i = 0; i < 3; ++i) {
        const Vec2 from = corner[i], to = corner[(i + 1) % 3];
        const double t = std::clamp(dot(p - from, to - from) / std::max(dot(to - from, to - from), 1e-24), 0.0, 1.0);
        near.off = std::min(near.off, length(from + (to - from) * t - p));
    }
    return near;
}

// How far from `from`, going `way`, the first of `sides` is met; none met, nothing.
std::optional<double> firstMet(Vec2 from, Vec2 way, std::span<const std::pair<Vec2, Vec2>> sides) {
    std::optional<double> met;
    for (const auto& [a, b] : sides) {
        const double across = cross(way, b - a);
        if (std::abs(across) < 1e-12) continue;
        const double t = cross(a - from, b - a) / across, s = cross(a - from, way) / across;
        if (s < -onALine || s > 1.0 + onALine || t < -onALine) continue;
        met = std::min(met.value_or(1e300), std::max(t, 0.0));
    }
    return met;
}

} // namespace

Cloth::Cloth(const ClothMesh& mesh, const Placement& start, Behaviour behaviour) : behaviour_(behaviour) {
    firstOf_.assign(mesh.panels.size(), none);
    positions_.resize(mesh.panels.size());
    // Cloth hidden in a pleat cut through whose face is in the panel sewn to it at the cut, and the cloth there
    // held shut against that face: looked for there once every panel is made. Where it lies with that one
    // pleat folded (`at`), how far behind, and as shown, as for cloth whose face is in its own panel.
    struct Elsewhere {
        uint32_t particle = 0;
        std::size_t panel = 0, pleat = 0;
        Vec2 at;
        double behind = 0.0, shown = 1.0, near = 0.0;
        bool shut = false;
    };
    std::vector<Elsewhere> elsewhere;
    struct ReachingElsewhere {
        uint32_t free = 0, hidden = 0;
        double rest = 0.0, tied = 0.0;  // its length, and its length to where the hidden one is held
        bool fold = false;
    };
    std::vector<ReachingElsewhere> reachingElsewhere;
    std::vector<double> masses;           // per particle, till every hidden one has given its weight to its face
    foldsWith_.resize(mesh.panels.size());
    opens_.resize(mesh.panels.size());
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const auto samePleats = [&](const PanelMesh& a, const PanelMesh& b) {
            return !a.pleats.empty() && a.pleats.size() == b.pleats.size() && std::ranges::equal(a.pleats, b.pleats, [](const Pleat& x, const Pleat& y) {
                return x.layer == y.layer && length(x.start - y.start) < 1e-6 && length(x.end - y.end) < 1e-6;
            });
        };
        std::size_t q = 0;
        while (q < p && !samePleats(mesh.panels[q], mesh.panels[p])) ++q;
        foldsWith_[p] = static_cast<uint32_t>(q);
    }
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const PanelMesh& panel = mesh.panels[p];
        if (p >= start.size() || start[p].size() != panel.points.size() || panel.triangles.empty()) continue;
        const auto first = static_cast<uint32_t>(at_.size());
        firstOf_[p] = first;
        at_.insert(at_.end(), start[p].begin(), start[p].end());
        panelOf_.insert(panelOf_.end(), panel.points.size(), static_cast<uint32_t>(p));
        flat_.insert(flat_.end(), panel.points.begin(), panel.points.end());
        lyingOn_.insert(lyingOn_.end(), panel.points.size(), 0);
        positions_[p] = start[p];

        // Where each point lies with the pressed pleats folded: two particles that lie together there do not push apart.
        // A pleat that narrows towards the hip line makes the panel narrower lower
        // down when it is folded, so what is hidden in it is measured with that one
        // pleat folded and no other: links that reach into it keep their length as
        // it is folded, and it lies under the face it lies under then.
        const double layer = panel.layerGap;
        const bool pressing = pressedPleats(panel);
        const bool opening = std::ranges::any_of(panel.pleats, [](const Pleat& pleat) { return pleat.opens > 0.0; });
        opens_[p] = opening ? 1 : 0;
        const std::size_t foldsBefore = folds_.size();
        std::vector<std::optional<std::size_t>> hidden(panel.points.size());
        for (std::size_t i = 0; i < panel.points.size(); ++i) {
            worn_.push_back(opening ? shut(panel, panel.points[i]) : pressing ? laidFolded(panel.pleats, panel.points[i], layer, panel.thickness).at : panel.points[i]);
            if (i < panel.pressedIn.size()) hidden[i] = panel.pressedIn[i];
            hidden_.push_back(hidden[i] ? 1 : 0);
        }
        std::vector<std::vector<Laid>> foldedBy(panel.pleats.size());
        const auto folded = [&](std::size_t pleat, uint32_t point) -> const Laid& {
            if (foldedBy[pleat].empty())
                for (const Vec2 flat : panel.points) foldedBy[pleat].push_back(laidFolded(std::span(&panel.pleats[pleat], 1), flat, layer, panel.thickness));
            return foldedBy[pleat][point];
        };
        // A link that reaches into a pressed pleat, or across one, keeps its length as that pleat is
        // folded, measured along the face: the layers' thickness is left out of it, as it is of the
        // ties, which reach a hidden particle where it is under the face.
        const auto restOf = [&](uint32_t a, uint32_t b) {
            std::optional<std::size_t> across = hidden[a] ? hidden[a] : hidden[b];
            for (std::size_t k = 0; k < panel.pleats.size() && (pressing || opening) && !across; ++k)
                if (crosses(panel.pleats[k], panel.points[a], panel.points[b])) across = k;
            if (!across) return length(panel.points[b] - panel.points[a]);
            const std::size_t pleat = *across;
            return length(folded(pleat, b).at - folded(pleat, a).at);
        };

        // A particle weighs a third of each triangle it is a corner of.
        std::vector<double> mass(panel.points.size(), 0.0);
        // Each side of a triangle keeps its flat length. A side shared by two
        // triangles also keeps their far corners apart, which resists folding.
        // Between two hidden particles nothing needs holding: both follow the face.
        // One that reaches a hidden particle is tied, once it is known what face that follows.
        struct Reaching {
            uint32_t free, hidden;
            double rest;
            bool fold;
        };
        std::vector<Reaching> reaching;
        // So is one whose ends lie together when the pleat is pressed: it would pull
        // one way and then the other, and the face over them holds them as they are.
        const double together = 4.0 * panel.thickness;
        const auto link = [&](std::vector<Link>& links, uint32_t a, uint32_t b, bool fold) {
            if (hidden[a] && hidden[b]) return;
            if (restOf(a, b) < together && length(panel.points[b] - panel.points[a]) > together) return;
            if (hidden[a] || hidden[b]) reaching.push_back({hidden[a] ? b : a, hidden[a] ? a : b, restOf(a, b), fold});
            else links.push_back({first + a, first + b, restOf(a, b)});
        };
        // Where a pleat that opens is still as good as shut, the cloth coming out lies on the fold: the two are one
        // layer to the cloth around, which the fold's particle keeps off for both.
        const double oneLayer = 0.7 * panel.layerGap;
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> farCorner;
        // A crease's side, by its two particles: its angle and hold; and the triangle first seen along it.
        std::map<std::pair<uint32_t, uint32_t>, const sim::Hinge*> creased;
        for (const sim::Hinge& hinge : panel.hinges) creased.emplace(std::minmax(hinge.a, hinge.b), &hinge);
        std::map<std::pair<uint32_t, uint32_t>, std::array<uint32_t, 3>> firstAlong;
        // The cloth a pleat that opens hides is not simulated: its two lines are joined across it instead.
        const auto foldedByItself = [&](uint32_t i) { return hidden[i] && panel.pleats[*hidden[i]].opens > 0.0; };
        std::vector<std::array<uint32_t, 3>> triangles = panel.triangles;
        std::vector<std::size_t> joinedBy;  // of each triangle added across a pleat that opens: the pleat
        if (opening)
            for (const Across& join : acrossTheOpening(panel)) triangles.push_back(join.corners), joinedBy.push_back(join.pleat);
        for (std::size_t n = 0; n < triangles.size(); ++n) {
            const std::array<uint32_t, 3>& t = triangles[n];
            const Vec2 a = panel.points[t[0]], b = panel.points[t[1]], c = panel.points[t[2]];
            const double area = std::abs(cross(b - a, c - a)) / 2.0;
            if (n < panel.triangles.size())
                for (const uint32_t corner : t) mass[corner] += area * behaviour_.weight / 3.0;
            if (std::ranges::any_of(t, foldedByItself)) continue;
            if (n >= panel.triangles.size())
                for (int i = 0; i < 3; ++i) {
                    const uint32_t from = t[i], to = t[(i + 1) % 3];
                    const PleatHere at = pleatHere(panel.pleats[joinedBy[n - panel.triangles.size()]], panel.points[to]);
                    if (std::abs(panel.points[to].y - panel.points[from].y) < onALine && std::abs(at.from - at.wide) <= onALine && restOf(from, to) < oneLayer)
                        lyingOn_[first + to] = 1;
                }
            for (int i = 0; i < 3; ++i) {
                const uint32_t from = t[i], to = t[(i + 1) % 3], far = t[(i + 2) % 3];
                const auto side = std::minmax(from, to);
                const auto seen = farCorner.find(side);
                if (seen == farCorner.end()) {
                    farCorner.emplace(side, far);
                    if (creased.contains(side)) firstAlong[side] = {from, to, far};
                    link(edges_, from, to, false);
                } else {
                    const auto crease = creased.find(side);
                    // The cloth hidden in a pressed pleat is not folded by itself, so a crease there is a plain fold.
                    if (crease != creased.end() && panel.creases[crease->second->crease].hold > 0.0 && !hidden[from] && !hidden[to] && !hidden[far] && !hidden[seen->second]) {
                        const std::array<uint32_t, 3>& along = firstAlong[side];  // the first triangle's side, its far corner on the left
                        const CreaseLine& line = panel.creases[crease->second->crease];
                        // Folded, the two layers lie a layer apart and the crease between them: its two triangles lean
                        // a little short of the full turn, as far as the far corners stand from the line.
                        const Vec2 sideFrom = panel.points[along[0]], sideTo = panel.points[along[1]];
                        const double stands = (std::abs(cross(sideTo - sideFrom, panel.points[along[2]] - sideFrom)) + std::abs(cross(sideTo - sideFrom, panel.points[far] - sideFrom))) /
                                              (2.0 * std::max(length(sideTo - sideFrom), 1e-9));
                        const double turned = line.angleAt((sideFrom + sideTo) * 0.5);  // as far as the crease is open there
                        const double whole = std::abs(radians(turned));
                        const double leans = 2.0 * std::atan2(panel.layerGap / 2.0 * std::sin(whole / 2.0), std::max(stands, 1e-9));
                        hinges_.push_back({first + along[0], first + along[1], first + along[2], first + far,
                                           std::copysign(std::max(whole - leans, 0.0), turned), line.hold});
                    } else {
                        link(folds_, seen->second, far, true);
                    }
                    seen->second = none;  // a side of two triangles is not on the outline
                }
            }
        }
        // The sides a pleat's hidden cloth could reach past: the outline, the sides of one triangle only, but for the edges the pleats' lines
        // end on, the side across, such as a hem, which the cloth hangs to however it is cut.
        std::set<std::pair<uint32_t, uint32_t>> across;
        for (const EdgeParticles& edge : panel.edges) {
            const auto endOfALine = [&](uint32_t i) {
                return std::ranges::any_of(panel.pleats, [&](const Pleat& pleat) {
                    return std::ranges::any_of(std::array{pleat.farStart, pleat.farMiddle, pleat.farEnd}, [&](Vec2 end) { return length(panel.points[i] - end) < onALine; });
                });
            };
            if (!pressing || std::ranges::none_of(edge.points, endOfALine)) continue;
            for (std::size_t k = 1; k < edge.points.size(); ++k) across.insert(std::minmax(edge.points[k - 1], edge.points[k]));
        }
        // Nor a cut through a pleat, which lies hidden in it: the cloth goes on there in the panel sewn to it.
        std::vector<std::pair<Vec2, Vec2>> sides;
        std::set<uint32_t> onTheSideAcross;
        for (const auto& [a, b] : across) onTheSideAcross.insert({a, b});
        std::vector<Vec2> sideEnds;  // where a side ends on the side across
        for (const auto& [side, far] : farCorner)
            if (far != none && !across.contains(side) && !(hidden[side.first] && hidden[side.second])) {
                sides.emplace_back(panel.points[side.first], panel.points[side.second]);
                for (const uint32_t end : {side.first, side.second})
                    if (onTheSideAcross.contains(end)) sideEnds.push_back(panel.points[end]);
            }
        // How far a side is, `way` from a point. From a point at a slanted hem the way can leave the panel
        // through the hem, past the corner where the side ends on it: then the side is as far as that corner.
        const auto toTheSide = [&](Vec2 from, Vec2 way) -> std::optional<double> {
            if (const std::optional<double> met = firstMet(from, way, sides)) return met;
            std::optional<double> corner;
            for (const Vec2 end : sideEnds)
                if (const double ahead = dot(end - from, way); ahead > 0.0) corner = std::min(corner.value_or(ahead), ahead);
            return corner;
        };
        // Where a hidden particle lies with its pleat folded: back under the face from the visible fold,
        // but no nearer the side than `clearOfTheSide`. A pleat deeper than the face between it and a side
        // would reach past the side seam, and the cloth sewn there bends in behind the face.
        const auto heldIn = [&](std::size_t pleat, uint32_t point) {
            Vec2 at = folded(pleat, point).at;
            const PleatHere here = pleatHere(panel.pleats[pleat], panel.points[point]);
            const Vec2 away = panel.pleats[pleat].foldAtStart ? here.along * -1.0 : here.along;
            const Vec2 fold = panel.points[point] - here.along * here.from;  // folded, the pleat lies on its start's line
            const Vec2 flatFold = panel.pleats[pleat].foldAtStart ? fold : fold + here.along * here.wide;
            if (const std::optional<double> room = toTheSide(flatFold, away)) {
                const double past = dot(at - fold, away), most = std::max(*room - clearOfTheSide, 0.0);
                if (past > most) at = at - away * (past - most);
            }
            return at;
        };
        // Each hidden particle under the face triangle it lies under when folded (heldIn), or
        // the nearest carried on past its side, as where a pleat is deeper than the
        // cloth beside it reaches; its weight goes to that triangle's corners. A pleat folds to the back of the
        // cloth, the side its triangles do not face, whatever the start is: a start carried over from a drape
        // has its hidden particles where the old pleats were, which say nothing of which way is behind.
        const std::size_t hiddenBefore = hiddenIn_.size();
        std::vector<std::optional<uint32_t>> tiedTo(panel.points.size());
        // The face's triangles as they lie with each pleat folded, in square cells about a triangle wide. A
        // point is looked for in its own cell and then in rings of cells round it, until no triangle further
        // out could be nearer: deep pleats lie under other pleats' hidden cloth, far from the face beside them.
        std::vector<uint32_t> faces;
        double triangleWide = 0.0;
        for (uint32_t k = 0; k < panel.triangles.size() && pressing; ++k) {
            const std::array<uint32_t, 3>& t = panel.triangles[k];
            if (hidden[t[0]] || hidden[t[1]] || hidden[t[2]]) continue;
            faces.push_back(k);
            triangleWide += std::max(length(panel.points[t[1]] - panel.points[t[0]]), length(panel.points[t[2]] - panel.points[t[0]]));
        }
        const double cell = faces.empty() ? 1.0 : std::max(triangleWide / static_cast<double>(faces.size()), 1e-3);
        using Cell = std::pair<std::int64_t, std::int64_t>;
        const auto cellOf = [&](Vec2 p) { return Cell{static_cast<std::int64_t>(std::floor(p.x / cell)), static_cast<std::int64_t>(std::floor(p.y / cell))}; };
        // Each cell's triangles in a row of one list, in the mesh's order.
        struct Cells {
            Cell lowest{}, highest{};
            std::vector<uint32_t> starts, triangles;
            std::span<const uint32_t> in(Cell c) const {
                if (starts.empty() || c.first < lowest.first || c.first > highest.first || c.second < lowest.second || c.second > highest.second) return {};
                const auto i = static_cast<std::size_t>((c.first - lowest.first) * (highest.second - lowest.second + 1) + (c.second - lowest.second));
                return std::span(triangles).subspan(starts[i], starts[i + 1] - starts[i]);
            }
        };
        std::vector<Cells> facesBy(panel.pleats.size());
        const auto facesFolded = [&](std::size_t pleat) -> const Cells& {
            Cells& cells = facesBy[pleat];
            if (!cells.starts.empty() || faces.empty()) return cells;
            std::vector<std::pair<Cell, Cell>> spans;  // each face's lowest and highest cell
            spans.reserve(faces.size());
            cells.lowest = {std::numeric_limits<std::int64_t>::max(), std::numeric_limits<std::int64_t>::max()};
            cells.highest = {std::numeric_limits<std::int64_t>::min(), std::numeric_limits<std::int64_t>::min()};
            for (const uint32_t k : faces) {
                const std::array<uint32_t, 3>& t = panel.triangles[k];
                const Vec2 a = folded(pleat, t[0]).at, b = folded(pleat, t[1]).at, c = folded(pleat, t[2]).at;
                const Cell low = cellOf({std::min({a.x, b.x, c.x}), std::min({a.y, b.y, c.y})});
                const Cell high = cellOf({std::max({a.x, b.x, c.x}), std::max({a.y, b.y, c.y})});
                spans.emplace_back(low, high);
                cells.lowest = {std::min(cells.lowest.first, low.first), std::min(cells.lowest.second, low.second)};
                cells.highest = {std::max(cells.highest.first, high.first), std::max(cells.highest.second, high.second)};
            }
            const std::int64_t rows = cells.highest.second - cells.lowest.second + 1;
            const auto index = [&](std::int64_t x, std::int64_t y) { return static_cast<std::size_t>((x - cells.lowest.first) * rows + (y - cells.lowest.second)); };
            cells.starts.assign(index(cells.highest.first, cells.highest.second) + 2, 0);
            const auto eachCell = [&](const std::pair<Cell, Cell>& span, const auto& does) {
                for (std::int64_t x = span.first.first; x <= span.second.first; ++x)
                    for (std::int64_t y = span.first.second; y <= span.second.second; ++y) does(index(x, y));
            };
            for (const auto& span : spans) eachCell(span, [&](std::size_t i) { ++cells.starts[i + 1]; });
            for (std::size_t i = 1; i < cells.starts.size(); ++i) cells.starts[i] += cells.starts[i - 1];
            cells.triangles.resize(cells.starts.back());
            std::vector<uint32_t> filled(cells.starts.begin(), cells.starts.end() - 1);
            for (std::size_t f = 0; f < faces.size(); ++f) eachCell(spans[f], [&](std::size_t i) { cells.triangles[filled[i]++] = faces[f]; });
            return cells;
        };
        // The face triangle a point lies under, `at` with one pleat folded, or the nearest carried on past
        // its side, among those `fits` lets through; none within `near` of it in the flat panel, nothing.
        // Of two as near, the one first in the mesh.
        const auto faceOver = [&](std::size_t pleat, uint32_t point, Vec2 at, double near, const auto& fits) -> std::optional<Hidden> {
            Hidden under{first + point};
            double best = 1e300;
            uint32_t bestTriangle = 0;
            const Cells& cells = facesFolded(pleat);
            if (cells.starts.empty()) return std::nullopt;
            const auto lookIn = [&](Cell c) {
                for (const uint32_t k : cells.in(c)) {
                    const std::array<uint32_t, 3>& t = panel.triangles[k];
                    if (length(panel.points[t[0]] - panel.points[point]) > near || !fits(t)) continue;
                    const Nearest nearest = nearestIn(at, folded(pleat, t[0]).at, folded(pleat, t[1]).at, folded(pleat, t[2]).at);
                    if (nearest.off < best || (nearest.off == best && nearest.off < 1e300 && k < bestTriangle)) {
                        best = nearest.off;
                        bestTriangle = k;
                        under.under = t;
                        under.share = nearest.share;
                    }
                }
            };
            const auto [x, y] = cellOf(at);
            const std::int64_t rings = std::max({x - cells.lowest.first, cells.highest.first - x, y - cells.lowest.second, cells.highest.second - y});
            for (std::int64_t r = 0; r <= rings; ++r) {
                for (std::int64_t i = -r; i <= r; ++i) {
                    lookIn({x + i, y - r});
                    if (r > 0) lookIn({x + i, y + r});
                }
                for (std::int64_t j = -r + 1; j <= r - 1; ++j) {
                    lookIn({x - r, y + j});
                    lookIn({x + r, y + j});
                }
                if (best <= static_cast<double>(r) * cell) break;  // what lies in further rings is at least this far
            }
            if (best > 1e299) return std::nullopt;
            return under;
        };
        for (uint32_t h = 0; h < panel.points.size(); ++h) {
            if (!hidden[h] || foldedByItself(h)) continue;
            const std::size_t pleat = *hidden[h];
            const double near = 2.0 * pleatHere(panel.pleats[pleat], panel.points[h]).wide;  // what could lie over it is no further
            // The face over it is the cloth on the side of the pleat's visible fold; the cloth on the other
            // side lies in the same place folded, but under it.
            const Pleat& folding = panel.pleats[pleat];
            const auto foldSide = [&](const std::array<uint32_t, 3>& t) {
                return std::ranges::all_of(t, [&](uint32_t corner) {
                    const PleatHere at = pleatHere(folding, panel.points[corner]);
                    return folding.foldAtStart ? at.from < onALine : at.from > at.wide - onALine;
                });
            };
            std::optional<Hidden> found = faceOver(pleat, h, heldIn(pleat, h), near, foldSide);
            if (!found && std::ranges::count(folding.lines, true) < 3) {
                const double shown = std::max(shownLayer, panel.thickness) / std::max(panel.thickness, 1e-9) * risen(pleatHere(folding, panel.points[h]).down);
                elsewhere.push_back({first + h, p, pleat, heldIn(pleat, h), folded(pleat, h).behind, shown, near, false});
                continue;
            }
            if (!found) {  // nothing over it: it moves as cloth of its own
                hidden[h].reset();
                hidden_[first + h] = 0;
                continue;
            }
            Hidden& under = *found;
            double faceBehind = 0.0, carried = 0.0;
            for (const double share : under.share) carried += std::max(share, 0.0);
            for (int k = 0; k < 3; ++k) {
                faceBehind += folded(pleat, under.under[k]).behind * under.share[k];
                mass[under.under[k]] += mass[h] * std::max(under.share[k], 0.0) / carried;
            }
            mass[h] = 0.0;
            under.behind = faceBehind - folded(pleat, h).behind;
            under.shown = std::max(shownLayer, panel.thickness) / std::max(panel.thickness, 1e-9) * risen(pleatHere(folding, panel.points[h]).down);
            for (uint32_t& corner : under.under) corner += first;
            tiedTo[h] = static_cast<uint32_t>(hiddenIn_.size());
            hiddenIn_.push_back(under);
        }
        // A tie is as long as it is to where the hidden particle is held.
        for (const Reaching& r : reaching) {
            if (!tiedTo[r.hidden] && hidden[r.hidden]) {
                const std::size_t pleat = *hidden[r.hidden];
                reachingElsewhere.push_back({first + r.free, first + r.hidden, r.rest, length(heldIn(pleat, r.hidden) - folded(pleat, r.free).at), r.fold});
                continue;
            }
            if (!tiedTo[r.hidden]) {
                (r.fold ? folds_ : edges_).push_back({first + r.free, first + r.hidden, r.rest});
                continue;
            }
            const std::size_t pleat = *hidden[r.hidden];
            const double rest = length(heldIn(pleat, r.hidden) - folded(pleat, r.free).at);
            (r.fold ? foldTies_ : edgeTies_).push_back({first + r.free, *tiedTo[r.hidden], rest});
        }
        // A pressed pleat is shut: the cloth where its far side ends lies against the face at its near
        // side, where the two meet when it is folded, and is held there.
        for (uint32_t i = 0; i < panel.points.size() && pressing; ++i) {
            if (hidden[i]) continue;
            for (std::size_t k = 0; k < panel.pleats.size(); ++k) {
                const PleatHere here = pleatHere(panel.pleats[k], panel.points[i]);
                if (!here.held() || std::abs(here.from - here.wide) > onALine) continue;
                const auto nearSide = [&](const std::array<uint32_t, 3>& t) {
                    return std::ranges::none_of(t, [&](uint32_t corner) { return corner == i || pleatHere(panel.pleats[k], panel.points[corner]).from > onALine; });
                };
                if (std::optional<Hidden> against = faceOver(k, i, folded(k, i).at, 2.0 * here.wide, nearSide)) {
                    for (uint32_t& corner : against->under) corner += first;
                    shutTies_.push_back({first + i, static_cast<uint32_t>(shutAgainst_.size()), 0.0});
                    shutAgainst_.push_back(*against);
                } else if (std::ranges::count(panel.pleats[k].lines, true) < 3) {
                    elsewhere.push_back({first + i, p, k, folded(k, i).at, 0.0, 1.0, 2.0 * here.wide, true});
                }
            }
        }
        // Shown, the cloth between two pressed pleats rises from where it comes out under one's fold to
        // the next one's fold, where it lies over that pleat's two layers: three layers in all, so that
        // each fold stands over the cloth beside it as a pressed pleat's does. Past the last fold the cloth
        // rises from the side, where it is one layer as the panel sewn to it is, so that the two meet. At
        // the pleated edge the pleats lie flat, sewn into what holds them there, and rise to their
        // thickness further down.
        // How much cloth shows between two pleats that open: what the cloth past the first or the last of them
        // rises over, so that it meets itself where the panel is sewn round.
        double between = 1e300;
        for (std::size_t k = 1; k < panel.pleats.size() && opening; ++k)
            if (panel.pleats[k].layer == panel.pleats[k - 1].layer)
                if (const double apart = length(panel.pleats[k].start - panel.pleats[k - 1].end); apart > onALine) between = std::min(between, apart);
        for (uint32_t i = 0; i < panel.points.size(); ++i) {
            double fromFold = 1e300, fromLaid = 1e300;  // to the nearest fold and laid-on line on its side, in cm
            double fromEdge = 1e300;                    // to the pleated edge
            double standsOut = 0.0;                     // how much further a fold stands out for having opened
            Vec2 awayFromFold{};
            for (std::size_t k = 0; k < panel.pleats.size() && (pressing || opening) && !hidden[i]; ++k) {
                const PleatHere here = pleatHere(panel.pleats[k], panel.points[i]);
                if (!here.held()) continue;
                fromEdge = std::min(fromEdge, std::max(here.down, 0.0));
                standsOut = std::max(standsOut, here.wide / 2.0 * std::sin(here.opened));  // as far as its folds have opened at this height
                const bool atStart = panel.pleats[k].foldAtStart;
                const double beforeStart = -here.from, pastEnd = here.from - here.wide;
                if (const double d = atStart ? beforeStart : pastEnd; d > -onALine && std::max(d, 0.0) < fromFold) {
                    fromFold = std::max(d, 0.0);
                    awayFromFold = atStart ? here.along * -1.0 : here.along;
                }
                if (const double d = atStart ? pastEnd : beforeStart; d > -onALine) fromLaid = std::min(fromLaid, std::max(d, 0.0));
            }
            double rises = 0.0;
            if (fromFold < 1e299 && fromLaid < 1e299) rises = fromLaid / std::max(fromLaid + fromFold, 1e-9);
            else if (between < 1e299 && !hidden[i]) rises = fromFold < 1e299 ? std::max(1.0 - fromFold / between, 0.0) : fromLaid < 1e299 ? std::min(fromLaid / between, 1.0) : 0.0;
            else if (fromFold < 1e299) {
                const std::optional<double> fromSide = toTheSide(panel.points[i], awayFromFold);
                if (fromSide) rises = *fromSide / std::max(*fromSide + fromFold, 1e-9);
            }
            lift_.push_back((2.0 * std::max(shownLayer, panel.thickness) * risen(fromEdge) + standsOut) * rises);  // towards the front: a pleat folds to the back of the cloth
        }
        for (const PanelMesh::InTheFold& in : panel.inTheFolds) {
            if (in.depth <= 0.0 || !hidden[in.point]) continue;
            mass[in.fold[0]] += mass[in.point] / 2.0;
            mass[in.out[0]] += mass[in.point] / 2.0;
            mass[in.point] = 0.0;
            zigzags_.push_back({first + in.point, {first + in.fold[0], first + in.fold[1]}, {first + in.out[0], first + in.out[1]},
                                in.foldShare, in.outShare, in.deep, in.depth, in.side, std::max(shownLayer, panel.thickness)});
        }
        if (pressing || opening)
            for (const std::array<uint32_t, 3>& t : panel.triangles)
                if (!panel.covered(t)) shownFaces_.push_back({first + t[0], first + t[1], first + t[2]});
        // Cloth with a pressed pleat under it is folded together with it: it bends as the layers do.
        std::vector<char> layered(panel.points.size(), 0);
        for (std::size_t k = hiddenBefore; k < hiddenIn_.size(); ++k)
            for (const uint32_t corner : hiddenIn_[k].under) layered[corner - first] = 1;
        const auto single = std::stable_partition(folds_.begin() + static_cast<std::ptrdiff_t>(foldsBefore), folds_.end(),
                                                  [&](const Link& fold) { return !(layered[fold.a - first] && layered[fold.b - first]); });
        layeredFolds_.insert(layeredFolds_.end(), single, folds_.end());
        folds_.erase(single, folds_.end());
        masses.insert(masses.end(), mass.begin(), mass.end());
    }
    // Cloth hidden in a pleat cut through lies under the face in the panel sewn to it at the cut, the one that
    // has the same pleat: the two pieces fold together as the whole did. Its weight goes to that face.
    std::map<uint32_t, uint32_t> tiedElsewhere;  // a hidden particle, and its place in hiddenIn_
    for (const Elsewhere& one : elsewhere) {
        const Pleat& pleat = mesh.panels[one.panel].pleats[one.pleat];
        std::optional<Hidden> best;
        double nearest = 1e300;
        for (std::size_t q = 0; q < mesh.panels.size(); ++q) {
            if (q == one.panel || firstOf_[q] == none) continue;
            const PanelMesh& other = mesh.panels[q];
            const auto same = std::ranges::find_if(other.pleats, [&](const Pleat& o) {
                return o.layer == pleat.layer && length(o.start - pleat.start) < 1e-6 && length(o.end - pleat.end) < 1e-6;
            });
            if (same == other.pleats.end()) continue;
            const std::span<const Pleat> alone(&*same, 1);
            std::vector<std::optional<Laid>> laid(other.points.size());
            const auto foldedThere = [&](uint32_t point) -> const Laid& {
                if (!laid[point]) laid[point] = laidFolded(alone, other.points[point], other.layerGap, other.thickness);
                return *laid[point];
            };
            for (const std::array<uint32_t, 3>& t : other.triangles) {
                if (other.covered(t) || length(other.points[t[0]] - flat_[one.particle]) > one.near) continue;
                const bool fits = std::ranges::all_of(t, [&](uint32_t corner) {
                    const PleatHere at = pleatHere(*same, other.points[corner]);
                    if (one.shut) return at.from <= onALine;
                    return same->foldAtStart ? at.from < onALine : at.from > at.wide - onALine;
                });
                if (!fits) continue;
                const Nearest found = nearestIn(one.at, foldedThere(t[0]).at, foldedThere(t[1]).at, foldedThere(t[2]).at);
                if (found.off >= nearest) continue;
                nearest = found.off;
                Hidden under{one.particle};
                under.share = found.share;
                double faceBehind = 0.0;
                for (int k = 0; k < 3; ++k) {
                    under.under[k] = firstOf_[q] + t[k];
                    faceBehind += foldedThere(t[k]).behind * found.share[k];
                }
                under.behind = faceBehind - one.behind;
                under.shown = one.shown;
                best = under;
            }
        }
        if (!best) {
            if (!one.shut) hidden_[one.particle] = 0;  // nothing over it: it moves as cloth of its own
            continue;
        }
        if (one.shut) {
            shutTies_.push_back({one.particle, static_cast<uint32_t>(shutAgainst_.size()), 0.0});
            best->behind = 0.0;
            shutAgainst_.push_back(*best);
            continue;
        }
        double carried = 0.0;
        for (const double share : best->share) carried += std::max(share, 0.0);
        for (int k = 0; k < 3; ++k) masses[best->under[k]] += masses[one.particle] * std::max(best->share[k], 0.0) / carried;
        masses[one.particle] = 0.0;
        tiedElsewhere[one.particle] = static_cast<uint32_t>(hiddenIn_.size());
        hiddenIn_.push_back(*best);
    }
    for (const ReachingElsewhere& r : reachingElsewhere) {
        if (const auto tied = tiedElsewhere.find(r.hidden); tied != tiedElsewhere.end()) (r.fold ? foldTies_ : edgeTies_).push_back({r.free, tied->second, r.tied});
        else (r.fold ? folds_ : edges_).push_back({r.free, r.hidden, r.rest});
    }
    for (const double m : masses) lightness_.push_back(m > 0.0 ? 1.0 / m : 0.0);
    pressPleats();
    show();
    before_ = at_;
    speed_.assign(at_.size(), Vec3{});
    own_ = lightness_;
    out_.assign(mesh.panels.size(), 0);
    draped_.assign(at_.size(), 0);
    put_.assign(mesh.panels.size(), Put::Arranged);
    for (const Stitch& stitch : mesh.stitches) {
        if (stitch.panelA >= firstOf_.size() || stitch.panelB >= firstOf_.size()) continue;
        if (firstOf_[stitch.panelA] == none || firstOf_[stitch.panelB] == none) continue;
        const uint32_t a = firstOf_[stitch.panelA] + stitch.pointA, b = firstOf_[stitch.panelB] + stitch.pointB;
        Thread thread{a, b, 0.0, stitch.seam};
        thread.left = gapOf(thread);
        threads_.push_back(thread);
    }

    // Particles are kept six tenths of a typical triangle side apart: close
    // enough that neighbours in the mesh are left alone, far enough that one
    // layer's particles cannot slip between another's. That holds a cloth as
    // thick as a new document's; a thicker one is kept further apart by as much
    // as it is thicker, a thinner one nearer.
    for (std::size_t p = 0; p < mesh.panels.size(); ++p)
        if (firstOf_[p] != none) thickness_ = std::max(thickness_, mesh.panels[p].thickness);
    offBody_.assign(at_.size(), fromBody());
    for (const Hidden& hidden : hiddenIn_)
        for (const uint32_t corner : hidden.under) offBody_[corner] = std::max(offBody_[corner], std::abs(hidden.behind) + thickness_ / 2.0);
    offBodyMost_ = offBody_.empty() ? fromBody() : std::ranges::max(offBody_);
    checkTheSeams();
    findAlone();
    if (!edges_.empty()) {
        std::vector<double> lengths;
        lengths.reserve(edges_.size());
        for (const Link& edge : edges_) lengths.push_back(edge.rest);
        const auto median = lengths.begin() + std::ssize(lengths) / 2;
        std::ranges::nth_element(lengths, median);
        apart_ = 0.6 * *median + thickerThanHeld();
    }
}

Vec3 Cloth::underFace(const Hidden& hidden) const {
    return at_[hidden.under[0]] * hidden.share[0] + at_[hidden.under[1]] * hidden.share[1] + at_[hidden.under[2]] * hidden.share[2];
}

void Cloth::findFacing() {
    // Which way the cloth over pressed pleats faces at each of its particles: its triangles' normals, added up.
    std::ranges::fill(facing_, Vec3{});
    facing_.resize(at_.size());
    for (const std::array<uint32_t, 3>& t : shownFaces_) {
        const Vec3 normal = cross(at_[t[1]] - at_[t[0]], at_[t[2]] - at_[t[0]]);
        for (const uint32_t corner : t) facing_[corner] = facing_[corner] + normal;
    }
    // The two sides of a seam that are both shown out from the cloth go out the same way, so that they meet.
    for (const Thread& thread : threads_) {
        if (!thread.holds || lift_[thread.a] == 0.0 || lift_[thread.b] == 0.0 || dot(facing_[thread.a], facing_[thread.b]) <= 0.0) continue;
        const Vec3 both = facing_[thread.a] + facing_[thread.b];
        facing_[thread.a] = both;
        facing_[thread.b] = both;
    }
}

void Cloth::show() {
    const auto shown = [&](uint32_t i) {
        const double size = length(facing_[i]);
        return lift_[i] == 0.0 || size < 1e-12 ? at_[i] : at_[i] + facing_[i] * (lift_[i] / size);
    };
    for (std::size_t p = 0; p < firstOf_.size(); ++p)
        if (firstOf_[p] != none)
            for (std::size_t k = 0; k < positions_[p].size(); ++k) positions_[p][k] = shown(firstOf_[p] + static_cast<uint32_t>(k));
    // What a pressed pleat hides is lifted with the face over it, its layers as far apart as the fold stands
    // out over the cloth under it (Hidden::shown): it stays between the two, and the cloth under the fold
    // goes on from the layer nearest it.
    const auto shownAt = [&](uint32_t i) -> Vec3& { return positions_[panelOf_[i]][i - firstOf_[panelOf_[i]]]; };
    for (const Hidden& hidden : hiddenIn_) {
        Vec3 lifted{};
        for (int k = 0; k < 3; ++k) lifted = lifted + (shownAt(hidden.under[k]) - at_[hidden.under[k]]) * hidden.share[k];
        const Vec3 face = underFace(hidden);
        shownAt(hidden.particle) = face + (at_[hidden.particle] - face) * hidden.shown + lifted;
    }
    // What a pleat that opens hides is shown folded in a Z between its visible fold and where the cloth comes
    // out (PanelMesh::InTheFold), wherever it follows the face.
    constexpr double shutWay = 0.3;  // cm
    for (const Zigzag& z : zigzags_) {
        const Vec3 fold = shownAt(z.fold[0]) + (shownAt(z.fold[1]) - shownAt(z.fold[0])) * z.foldShare;
        const Vec3 out = shownAt(z.out[0]) + (shownAt(z.out[1]) - shownAt(z.out[0])) * z.outShare;
        const Vec3 facing = facing_[z.fold[0]] + facing_[z.fold[1]], down = at_[z.fold[1]] - at_[z.fold[0]];
        const Vec3 along = cross(facing, down);
        if (length(facing) < 1e-12 || length(along) < 1e-12) continue;
        const Vec3 behind = normalized(facing) * -z.layer;
        // Back towards the fold it came from; where the pleat is shut the two lie on each other, and the way is
        // across the cloth's face.
        const Vec3 back = (out - fold) + normalized(along) * (z.side * shutWay);
        const Vec3 inner = out - normalized(back) * z.depth + behind;
        shownAt(z.point) = z.deep < 0.5 ? fold + (inner - fold) * (2.0 * z.deep) : inner + (out - inner) * (2.0 * z.deep - 1.0);
        at_[z.point] = shownAt(z.point);  // it is where it is shown
    }
}

void Cloth::takeOffWhatIsShown() {
    findFacing();  // the way the cloth faces, as it is handed in
    for (std::size_t i = 0; i < at_.size(); ++i) {
        const double size = length(facing_[i]);
        if (lift_[i] != 0.0 && size > 1e-12) at_[i] = at_[i] - facing_[i] * (lift_[i] / size);
    }
    pressPleats();
    show();
}

void Cloth::pressPleats() {
    findFacing();
    for (const Hidden& hidden : hiddenIn_) {
        // Behind the face the way it faces there, as it does at its particles: smoothly from one of its
        // triangles to the next, so that the layers under it are as smooth as it is.
        Vec3 normal{};
        for (int k = 0; k < 3; ++k) {
            const double size = length(facing_[hidden.under[k]]);
            if (size > 1e-12) normal = normal + facing_[hidden.under[k]] * (hidden.share[k] / size);
        }
        if (length(normal) < 1e-6) {  // a face folded flat on itself: its own triangle's way
            const Vec3 a = at_[hidden.under[0]], b = at_[hidden.under[1]], c = at_[hidden.under[2]];
            normal = cross(b - a, c - a);
        }
        const double size = length(normal);
        at_[hidden.particle] = underFace(hidden) + (size > 1e-12 ? normal * (hidden.behind / size) : Vec3{});
    }
}

void Cloth::leaveOut(const std::vector<uint32_t>& panels) {
    std::vector<char> out(out_.size(), 0);
    for (const uint32_t panel : panels)
        if (panel < out.size()) out[panel] = 1;
    if (out == out_) return;
    if (held_ && out[panelOf_[held_->particle]]) letGo();
    for (std::size_t i = 0; i < at_.size(); ++i) {
        const uint32_t panel = panelOf_[i];
        if (out[panel] == out_[panel]) continue;
        lightness_[i] = out[panel] ? 0.0 : own_[i];
        speed_[i] = {};
        before_[i] = at_[i];
    }
    out_ = std::move(out);
    bool joined = false;
    for (Thread& thread : threads_) {
        const bool holds = !out_[panelOf_[thread.a]] && !out_[panelOf_[thread.b]];
        if (holds && !thread.holds) {  // taken back: drawn closed again from where its two sides are
            thread.left = gapOf(thread);
            joined = true;
        }
        thread.holds = holds;
    }
    if (joined) sewAgain();
    if (!sewing()) markDraped();
    measureOpenSeams();  // a seam of a panel left out holds nothing: it is not open any more
    findAlone();
}

std::optional<uint32_t> Cloth::particleAt(uint32_t panel, uint32_t point) const {
    if (panel >= firstOf_.size() || firstOf_[panel] == none || point >= positions_[panel].size()) return std::nullopt;
    return firstOf_[panel] + point;
}

void Cloth::hold(uint32_t panel, uint32_t point, Vec3 to) {
    std::optional<uint32_t> particle = particleAt(panel, point);
    if (!particle || out_[panel] || !somewhere(to)) return;
    if (const auto zigzag = std::ranges::find(zigzags_, *particle, &Zigzag::point); zigzag != zigzags_.end()) particle = zigzag->fold[0];
    else if (hidden_[*particle]) {  // the face over it, at the corner it follows most
        const auto over = std::ranges::find(hiddenIn_, *particle, &Hidden::particle);
        if (over == hiddenIn_.end()) return;
        particle = over->under[std::ranges::max_element(over->share) - over->share.begin()];
    }
    if (held_ && held_->particle == *particle) {
        held_->to = to;
        return;
    }
    letGo();
    held_ = Held{*particle, lightness_[*particle], to};
    lightness_[*particle] = 0.0;  // the hand moves it; the cloth does not
}

void Cloth::letGo() {
    if (!held_) return;
    lightness_[held_->particle] = held_->lightness;
    held_.reset();
}

void Cloth::pin(uint32_t panel, uint32_t point) {
    const std::optional<uint32_t> particle = particleAt(panel, point);
    if (!particle) return;
    if (held_ && held_->particle == *particle) letGo();
    own_[*particle] = lightness_[*particle] = 0.0;
}

std::vector<uint32_t> Cloth::draped() const {
    std::vector<uint32_t> panels;
    for (std::size_t p = 0; p < firstOf_.size(); ++p)
        if (firstOf_[p] != none && draped_[firstOf_[p]] != 0) panels.push_back(static_cast<uint32_t>(p));
    return panels;
}

void Cloth::drape(uint32_t panel) {
    if (panel < firstOf_.size() && firstOf_[panel] != none)
        std::ranges::fill_n(draped_.begin() + firstOf_[panel], std::ssize(positions_[panel]), std::uint8_t{1});
}

double Cloth::fastest() const {
    double squared = 0.0;
    for (const Vec3& v : speed_) squared = std::max(squared, dot(v, v));
    return std::sqrt(squared);
}

bool Cloth::sound() const {
    return std::ranges::all_of(at_, somewhere);
}

} // namespace twintailor::sim
