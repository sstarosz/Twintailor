#include "twintailor/sim/Cloth.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <span>
#include <utility>
#include <vector>

#include "Arranging.h"
#include "twintailor/sim/Body.h"

namespace twintailor::sim {

namespace {

constexpr std::uint32_t none = 0xFFFFFFFFU;   // as a panel's first particle: it has none
constexpr double stepSeconds = 1.0 / 60.0;  // how far Cloth::step moves time on
constexpr double closedWithin = 0.2;        // cm: a stitch this short is closed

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

// Whether the straight way between two points of the flat panel crosses cloth of a
// pressed pleat, which is folded away between them.
bool crosses(const Pleat& pleat, Vec2 a, Vec2 b) {
    const PleatHere atA = pleatHere(pleat, a), atB = pleatHere(pleat, b);
    if (!atA.fitted) return false;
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
        positions_[p] = start[p];

        // Where each point lies with the pressed pleats folded: two particles that lie together there do not push apart.
        // A pleat that narrows towards the hip line makes the panel narrower lower
        // down when it is folded, so what is hidden in it is measured with that one
        // pleat folded and no other: links that reach into it keep their length as
        // it is folded, and it lies under the face it lies under then.
        const double layer = panel.layerGap;
        const bool pressing = pressedPleats(panel);
        const std::size_t foldsBefore = folds_.size();
        std::vector<std::optional<std::size_t>> hidden(panel.points.size());
        for (std::size_t i = 0; i < panel.points.size(); ++i) {
            worn_.push_back(pressing ? laidFolded(panel.pleats, panel.points[i], layer, panel.thickness).at : panel.points[i]);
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
            for (std::size_t k = 0; k < panel.pleats.size() && pressing && !across; ++k)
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
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> farCorner;
        // A crease's side, by its two particles: its angle and hold; and the triangle first seen along it.
        std::map<std::pair<uint32_t, uint32_t>, const sim::Hinge*> creased;
        for (const sim::Hinge& hinge : panel.hinges) creased.emplace(std::minmax(hinge.a, hinge.b), &hinge);
        std::map<std::pair<uint32_t, uint32_t>, std::array<uint32_t, 3>> firstAlong;
        for (const std::array<uint32_t, 3>& t : panel.triangles) {
            const Vec2 a = panel.points[t[0]], b = panel.points[t[1]], c = panel.points[t[2]];
            const double area = std::abs(cross(b - a, c - a)) / 2.0;
            for (const uint32_t corner : t) mass[corner] += area * behaviour_.weight / 3.0;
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
            if (!hidden[h]) continue;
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
                if (!here.fitted || std::abs(here.from - here.wide) > onALine) continue;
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
        for (uint32_t i = 0; i < panel.points.size(); ++i) {
            double fromFold = 1e300, fromLaid = 1e300;  // to the nearest fold and laid-on line on its side, in cm
            double fromEdge = 1e300;                    // to the pleated edge
            Vec2 awayFromFold{};
            for (std::size_t k = 0; k < panel.pleats.size() && pressing && !hidden[i]; ++k) {
                const PleatHere here = pleatHere(panel.pleats[k], panel.points[i]);
                if (!here.fitted) continue;
                fromEdge = std::min(fromEdge, std::max(here.down, 0.0));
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
            else if (fromFold < 1e299) {
                const std::optional<double> fromSide = toTheSide(panel.points[i], awayFromFold);
                if (fromSide) rises = *fromSide / std::max(*fromSide + fromFold, 1e-9);
            }
            lift_.push_back(2.0 * std::max(shownLayer, panel.thickness) * rises * risen(fromEdge));  // towards the front: a pleat folds to the back of the cloth
        }
        if (pressing)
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
    if (hidden_[*particle]) {  // the face over it, at the corner it follows most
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

//----------------------------------------------------------------------------
// Cloth::step, a sixtieth of a second of the cloth's motion: the particles
// move freely and are then put right, sub-step by sub-step.

namespace {

constexpr double outOfReach = std::numeric_limits<double>::infinity();  // a body too far to be met this step
constexpr int subSteps = 30;
constexpr double gravity = 981.0;     // cm per second squared
constexpr double seamSpeed = 40.0;    // cm per second: how fast a stitch's thread is drawn in
constexpr double leadSpeed = 300.0;    // cm per second: how fast a held particle follows the hand
constexpr double heldWhileSewing = 0.03;  // how much of its weight cloth feels while its seams are closing
constexpr double topSpeed = 600.0;    // cm per second: nothing moves faster than this
constexpr double restingWithin = 0.05;  // cm: resting cloth comes no further than this inside its distance from the body
constexpr int mostWaysOut = 32;         // tries to bring a particle from deep inside the body out of it
constexpr double mostTurnPerPass = 0.1;  // radians: how far a crease turns its two sides in one correction, so that a fold closes over a few
constexpr double layersPressed = 3.0;   // a pressed pleat: its face and the two layers under it bend together

// A point put at least `distance` out of the body: straight out, and again where one way out leads only part of
// the way.
void putOutside(const DistanceField& field, Vec3& at, double distance) {
    for (int tries = 0; tries < mostWaysOut; ++tries) {
        const Contact contact = field.contact(at);
        if (contact.distance >= distance - restingWithin) return;
        at = at + contact.outward * (distance - contact.distance);
    }
}

} // namespace

// How a correction to a link is shared between its two ends: by their
// lightness, less a little for a compliant link, which gives instead. Worked
// out once per step, so that the many solves in it need no division.
void Cloth::share(std::vector<Link>& links, double compliance, double stepSquared) const {
    for (Link& link : links) {
        const double wa = lightness_[link.a], wb = lightness_[link.b];
        const double whole = wa + wb + compliance / stepSquared;
        link.shareA = wa + wb > 0.0 ? wa / whole : 0.0;
        link.shareB = wa + wb > 0.0 ? wb / whole : 0.0;
    }
}

// Moves the two ends of every link so that it is its rest length again.
void Cloth::solve(const std::vector<Link>& links) {
    Vec3* const at = at_.data();
    for (const Link& link : links) {
        const Link l = link;  // read once: the writes below cannot change it
        const Vec3 a = at[l.a], b = at[l.b];
        const double dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
        const double squared = dx * dx + dy * dy + dz * dz;
        if (squared < 1e-18) continue;
        const double over = 1.0 - l.rest / std::sqrt(squared);  // the part of the link that is too much
        const double toA = over * l.shareA, toB = over * l.shareB;
        at[l.a] = {a.x + dx * toA, a.y + dy * toA, a.z + dz * toA};
        at[l.b] = {b.x - dx * toB, b.y - dy * toB, b.z - dz * toB};
    }
}

// Turns the two triangles on either side of every crease towards the angle it asks for, as a
// hinge: the dihedral angle between them, positive when the front sides come together, is worked
// out from where the four particles are, and the four are moved along its gradient, the lighter
// further, by as much as the hinge's hold lets them give.
void Cloth::solve(const std::vector<Hinge>& hinges) {
    for (const Hinge& hinge : hinges) {
        const Vec3 p1 = at_[hinge.a], p2 = at_[hinge.b], p3 = at_[hinge.left], p4 = at_[hinge.right];
        const Vec3 edge = p2 - p1;
        const double along = length(edge);
        if (along < 1e-9) continue;
        const Vec3 left = cross(edge, p3 - p1), right = cross(p1 - p2, p4 - p2);  // each triangle's normal, as long as twice its area
        const double leftSquared = dot(left, left), rightSquared = dot(right, right);
        if (leftSquared < 1e-12 || rightSquared < 1e-12) continue;
        const Vec3 leftFacing = left * (1.0 / std::sqrt(leftSquared)), rightFacing = right * (1.0 / std::sqrt(rightSquared));
        double turned = std::atan2(dot(cross(rightFacing, leftFacing), edge) / along, dot(rightFacing, leftFacing));
        // Which way round to the target: from flat the short way is the way the crease turns, even for a half turn.
        if (hinge.turn > 0.0 && turned < -std::numbers::pi / 2.0) turned += 2.0 * std::numbers::pi;
        if (hinge.turn < 0.0 && turned > std::numbers::pi / 2.0) turned -= 2.0 * std::numbers::pi;
        const double wrong = std::clamp(turned - hinge.turn, -mostTurnPerPass, mostTurnPerPass);
        // How each particle moves the angle: the far corners by one over their height over the side, along their
        // triangle's normal; the ends of the side by what keeps the sum of forces and of turns nothing.
        const Vec3 g3 = left * (along / leftSquared), g4 = right * (along / rightSquared);
        const double u3 = dot(p3 - p1, edge) / (along * along), u4 = dot(p4 - p1, edge) / (along * along);
        const std::array<Vec3, 4> push{g3 * (u3 - 1.0) + g4 * (u4 - 1.0), g3 * -u3 + g4 * -u4, g3, g4};
        const std::array<uint32_t, 4> who{hinge.a, hinge.b, hinge.left, hinge.right};
        double whole = hinge.give;
        for (std::size_t k = 0; k < 4; ++k) whole += lightness_[who[k]] * dot(push[k], push[k]);
        if (whole <= hinge.give || whole < 1e-12) continue;
        const double by = -wrong / whole;
        for (std::size_t k = 0; k < 4; ++k) at_[who[k]] = at_[who[k]] + push[k] * (by * lightness_[who[k]]);
    }
}

// The same for ties to hidden particles: the correction is shared between the free
// particle and the corners of the face the hidden one follows, by their lightness and
// by how much of the hidden one's place each corner makes.
void Cloth::solve(const std::vector<Tie>& ties, const std::vector<Hidden>& faces, double give) {
    for (const Tie& tie : ties) {
        const Hidden& hidden = faces[tie.hidden];
        const Vec3 apart = at_[tie.free] - underFace(hidden);
        const double gap = length(apart);
        if (gap < 1e-9) continue;
        const Vec3 along = apart * (1.0 / gap);
        std::array<uint32_t, 4> who{tie.free, hidden.under[0], hidden.under[1], hidden.under[2]};
        std::array<double, 4> how{1.0, -hidden.share[0], -hidden.share[1], -hidden.share[2]};
        for (std::size_t k = 1; k < 4; ++k)
            if (who[k] == tie.free) how[0] += std::exchange(how[k], 0.0);
        double whole = give;
        for (std::size_t k = 0; k < 4; ++k) whole += how[k] * how[k] * lightness_[who[k]];
        if (whole <= give) continue;
        const double by = (tie.rest - gap) / whole;
        for (std::size_t k = 0; k < 4; ++k) at_[who[k]] = at_[who[k]] + along * (by * how[k] * lightness_[who[k]]);
    }
}

// A panel put under the floor goes up, as a whole and at rest, to stand on it.
// Seams it was lifted away from are drawn closed again.
void Cloth::liftPlacedPanels(double floor) {
    bool lifted = false;
    for (std::size_t p = 0; p < firstOf_.size(); ++p) {
        if (put_[p] == Put::No || firstOf_[p] == none || out_[p] != 0) continue;
        const std::size_t first = firstOf_[p], end = first + positions_[p].size();
        double lowest = std::numeric_limits<double>::infinity();
        bool free = true;  // none of it is pinned or held
        for (std::size_t i = first; i < end; ++i) {
            lowest = std::min(lowest, at_[i].y);
            free = free && (lightness_[i] > 0.0 || hidden_[i]);
        }
        if (!free || lowest >= floor) continue;
        const double up = floor + fromBody() - lowest;
        for (std::size_t i = first; i < end; ++i) {
            at_[i].y += up;
            speed_[i] = {};
        }
        lifted = true;
    }
    if (!lifted) return;
    for (Thread& thread : threads_) {
        const double gap = gapOf(thread);
        if (!thread.holds || gap <= std::max(thread.left, closedWithin)) continue;
        thread.left = gap;
        sewAgain();
    }
}

void Cloth::step(const Body& body) {
    constexpr double h = stepSeconds / subSteps;
    const double standing = body.floor + fromBody();  // how high a particle is that rests on the floor
    liftPlacedPanels(body.floor);

    // What each particle could reach during this step: only that is looked at
    // in the sub-steps. How far a particle can get follows from how fast the
    // cloth is moving now, with room for what gravity and the seams can add.
    const double fastestNow = fastest();
    const double reach = offBodyMost_ + 0.2 + 1.5 * stepSeconds * (fastestNow + gravity * stepSeconds + seamSpeed);
    clearance_.assign(at_.size(), outOfReach);
    // How much nearer the body can come, at most, for each cm a particle
    // moves: what the grid of its distances allows.
    const DistanceField* const field = body.field.get();
    const double nearing = field ? std::max(1.0, std::numbers::sqrt3 * field->steepest()) : 1.0;
    // What was carried into the body, or is under the floor, was put there. It
    // is put outside now, before speed is measured, so that it gains none.
    for (std::size_t i = 0; i < at_.size(); ++i) {
        if (lightness_[i] == 0.0) continue;
        if (field) {
            double away = field->contact(at_[i]).distance;
            if (away < offBody_[i] - restingWithin && put_[panelOf_[i]] == Put::Carried) {
                putOutside(*field, at_[i], offBody_[i]);
                away = field->contact(at_[i]).distance;
            }
            if (away < reach) clearance_[i] = away;
        }
        if (at_[i].y < standing - restingWithin) at_[i].y = standing;
    }
    for (std::size_t p = 0; p < put_.size(); ++p)
        if (out_[p] == 0) put_[p] = Put::No;  // one left out stays as it was put, until it takes part
    stepFrom_ = at_;
    share(edges_, behaviour_.stretch, h * h);
    share(folds_, bends(), h * h);
    share(layeredFolds_, bends() / layersPressed, h * h);
    for (Hinge& hinge : hinges_) hinge.give = bends() / (4.0 * h * h) * (1.0 - hinge.hold) / std::max(hinge.hold, 1e-3);
    findClosePairs(fastestNow);
    // While stitches are still being drawn closed the cloth is as good as
    // held in place: it barely feels its weight, so the pieces meet where
    // they were arranged instead of falling to the floor first.
    // Nor does the body's friction hold it back then: a seam pulling cloth
    // along the body would be held open by it. Draped cloth keeps both, so that
    // it stays where it is while a new seam closes. The two of each are picked
    // by Cloth::draped_: not draped, and draped.
    const std::array<double, 2> weight{gravity * (sewing() ? heldWhileSewing : 1.0), gravity};
    const std::array<double, 2> friction{sewing() ? 0.0 : behaviour_.friction, behaviour_.friction};
    for (int sub = 0; sub < subSteps; ++sub) {
        // Move freely.
        for (std::size_t i = 0; i < at_.size(); ++i) {
            before_[i] = at_[i];
            if (lightness_[i] == 0.0) continue;
            speed_[i].y -= weight[draped_[i]] * h;
            at_[i] = at_[i] + speed_[i] * h;
        }
        // The hand: the held particle goes towards where it is led.
        if (held_) {
            Vec3& at = at_[held_->particle];
            const Vec3 left = held_->to - at;
            const double far = length(left), most = leadSpeed * h;
            at = far > most ? at + left * (most / far) : held_->to;
        }
        // Then put right what that broke, twice over: lengths, folds and
        // stitches first, then the body and the floor, which always win.
        for (int pass = 0; pass < 2; ++pass) {
            solve(edges_);
            solve(edgeTies_, hiddenIn_, behaviour_.stretch / (h * h));
            solve(shutTies_, shutAgainst_, behaviour_.stretch / (h * h));
            if (pass == 0) {
                solve(folds_);
                solve(layeredFolds_);
                solve(hinges_);
                solve(foldTies_, hiddenIn_, bends() / (h * h));
            }
            for (Thread& thread : threads_) {
                if (!thread.holds) continue;
                // A stitch is a thread being drawn in: it may be no longer than
                // the thread has left, and it carries weight like any thread.
                if (pass == 0) thread.left = std::max(0.0, thread.left - seamSpeed * h);
                const double wa = lightness_[thread.a], wb = lightness_[thread.b];
                if (wa + wb <= 0.0) continue;
                const Vec3 apart = at_[thread.b] - at_[thread.a];
                const double gap = length(apart);
                if (gap < 1e-9 || gap <= thread.left) continue;
                const Vec3 along = apart * ((gap - thread.left) / gap / (wa + wb));
                at_[thread.a] = at_[thread.a] + along * wa;
                at_[thread.b] = at_[thread.b] - along * wb;
            }
            // Cloth keeps clear of cloth. Most listed pairs are not touching: those cost one comparison.
            {
                Vec3* const at = at_.data();
                const double* const light = lightness_.data();
                const double apartSquared = apart_ * apart_;
                for (const Pair& pair : close_) {
                    Vec3& a = at[pair.a];
                    Vec3& b = at[pair.b];
                    const double dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z;
                    const double squared = dx * dx + dy * dy + dz * dz;
                    if (squared >= apartSquared || squared < 1e-18) continue;
                    const double gap = std::sqrt(squared);
                    const double wa = light[pair.a], wb = light[pair.b];
                    const double push = (apart_ - gap) / gap / (wa + wb);
                    a.x -= dx * push * wa, a.y -= dy * push * wa, a.z -= dz * push * wa;
                    b.x += dx * push * wb, b.y += dy * push * wb, b.z += dz * push * wb;
                }
            }
            // Nothing may be inside the body or under the floor. What is
            // pushed out is also held back sideways, by friction.
            for (std::size_t i = 0; i < at_.size(); ++i) {
                if (lightness_[i] == 0.0) continue;
                const bool bodyInReach = field && clearance_[i] < outOfReach;
                if (!bodyInReach && at_[i].y >= standing) continue;  // nothing within reach
                const auto pushOut = [&](Vec3 outward, double depth) {
                    at_[i] = at_[i] + outward * depth;
                    const Vec3 moved = at_[i] - before_[i];
                    const Vec3 sideways = moved - outward * dot(moved, outward);
                    const double slid = length(sideways);
                    if (slid > 1e-12) at_[i] = at_[i] - sideways * (std::min(slid, friction[draped_[i]] * depth) / slid);
                };
                if (bodyInReach) {
                    // Still clear of the body: since the step began it has not
                    // moved far enough to touch it, so nothing asked here could
                    // push it out. Most of a garment is clear most of the time.
                    const Vec3 moved = at_[i] - stepFrom_[i];
                    const double room = clearance_[i] - offBody_[i];
                    const bool clear = room > 0.0 && nearing * nearing * dot(moved, moved) < room * room;
                    if (!clear) {
                        const Contact contact = field->contact(at_[i]);
                        if (contact.distance < offBody_[i]) pushOut(contact.outward, offBody_[i] - contact.distance);
                    }
                }
                if (at_[i].y < standing) pushOut({0.0, 1.0, 0.0}, standing - at_[i].y);
            }
        }
        // The speed is whatever movement is left.
        const double keep = std::max(0.0, 1.0 - behaviour_.airDrag * h);
        for (std::size_t i = 0; i < at_.size(); ++i) {
            if (lightness_[i] == 0.0) {
                speed_[i] = {};
                continue;
            }
            speed_[i] = (at_[i] - before_[i]) * (keep / h);
            const double fast = length(speed_[i]);
            if (fast > topSpeed) speed_[i] = speed_[i] * (topSpeed / fast);
        }
    }
    pressPleats();
    time_ += stepSeconds;
    measureOpenSeams();
    checkTheSeams();
    show();
}

//----------------------------------------------------------------------------
// Cloth against cloth: which pairs of particles could touch during a step.
// The step keeps them apart.

namespace {

constexpr double neighbourly = 2.1;  // particles closer than this many collision distances (as for a new document's fabric) in the flat pattern do not collide

} // namespace

void Cloth::findAlone() {
    alone_.assign(at_.size(), 0);
    for (const Thread& thread : threads_)
        if (thread.holds) alone_[thread.a] = alone_[thread.b] = 1;
    for (std::size_t i = 0; i < at_.size(); ++i)
        if (out_[panelOf_[i]] || hidden_[i]) alone_[i] = 1;
}

// Lists the pairs of particles that could come within `apart_` of each other
// during a step, using a grid of cells to look only nearby.
void Cloth::findClosePairs(double fastestNow) {
    close_.clear();
    if (!behaviour_.collidesWithItself || apart_ <= 0.0 || at_.empty()) return;
    // Two particles approach at most twice the fastest speed; beyond a few cm of slack the search would cost too much.
    const double range = apart_ + std::min(2.0 * fastestNow * stepSeconds, 2.0 * apart_);
    const double cell = range;

    // Particles sorted by cell: the classic counting sort into a hashed table.
    // Its size is a power of two, so that a slot is found with a mask rather
    // than a division (27 of them for every particle), and it is kept from
    // step to step.
    const std::size_t table = std::bit_ceil(at_.size() * 2 + 1);
    const auto slot = [mask = table - 1](std::int64_t x, std::int64_t y, std::int64_t z) {
        std::uint64_t h = static_cast<std::uint64_t>(x) * 92837111ULL ^ static_cast<std::uint64_t>(y) * 689287499ULL ^ static_cast<std::uint64_t>(z) * 283923481ULL;
        h ^= h >> 29;  // the high bits too, which a mask alone would not see
        return static_cast<std::size_t>(h & mask);
    };
    cellOf_.resize(at_.size());
    for (std::size_t i = 0; i < at_.size(); ++i)
        cellOf_[i] = {static_cast<std::int64_t>(std::floor(at_[i].x / cell)), static_cast<std::int64_t>(std::floor(at_[i].y / cell)),
                      static_cast<std::int64_t>(std::floor(at_[i].z / cell))};
    std::vector<uint32_t>& first = slotFirst_;
    first.assign(table + 1, 0);
    bySlot_.resize(at_.size());
    lookedBy_.assign(table, 0);
    for (const auto& [x, y, z] : cellOf_) ++first[slot(x, y, z)];
    for (std::size_t i = 1; i <= table; ++i) first[i] += first[i - 1];
    for (std::size_t i = at_.size(); i-- > 0;) bySlot_[--first[slot(cellOf_[i][0], cellOf_[i][1], cellOf_[i][2])]] = static_cast<uint32_t>(i);
    const std::vector<uint32_t>& sorted = bySlot_;
    const double neighbours = neighbourly * (apart_ - thickerThanHeld());

    for (uint32_t i = 0; i < at_.size(); ++i) {
        if (alone_[i]) continue;
        const auto [cx, cy, cz] = cellOf_[i];
        // Two of the 27 cells around can share a slot of the table: it is
        // looked through once, so that no pair is listed, and pushed apart, twice.
        const uint32_t mark = i + 1;
        for (std::int64_t x = cx - 1; x <= cx + 1; ++x)
            for (std::int64_t y = cy - 1; y <= cy + 1; ++y)
                for (std::int64_t z = cz - 1; z <= cz + 1; ++z) {
                    const std::size_t s = slot(x, y, z);
                    if (lookedBy_[s] == mark) continue;
                    lookedBy_[s] = mark;
                    for (uint32_t n = first[s]; n < first[s + 1]; ++n) {
                        const uint32_t j = sorted[n];
                        if (j <= i || alone_[j]) continue;
                        if (lightness_[i] == 0.0 && lightness_[j] == 0.0) continue;
                        const Vec3 between = at_[j] - at_[i];
                        if (dot(between, between) > range * range) continue;
                        // Particles this close in the flat pattern are neighbours, held
                        // apart by the mesh itself: an edge joins them, or nearly. So are
                        // those this close with the pressed pleats folded, which lie together.
                        // Pieces cut from one pleated panel are one cloth.
                        if (foldsWith_[panelOf_[i]] == foldsWith_[panelOf_[j]]) {
                            const Vec2 flat = flat_[j] - flat_[i], worn = worn_[j] - worn_[i];
                            if (dot(flat, flat) < neighbours * neighbours || dot(worn, worn) < neighbours * neighbours) continue;
                        }
                        close_.push_back({i, j});
                    }
                }
    }
    // A slot can also hold a cell further away: its particles are out of range and left out.
}

//----------------------------------------------------------------------------
// The seams of a cloth: how far apart they are, when sewing is over and which
// of them stayed open.

namespace {

constexpr double givingUpAfter = 3.0;  // seconds after the last thread is drawn in, a stitch that will not close is left as it is

} // namespace

double Cloth::gapOf(const Thread& thread) const { return length(at_[thread.b] - at_[thread.a]); }

void Cloth::checkTheSeams() {
    if (seamsClosed_) return;
    if (std::ranges::any_of(threads_, [](const Thread& t) { return t.holds && t.left > 0.0; })) return;
    if (drawnInAt_ < 0.0) drawnInAt_ = time_;
    const bool allClosed = std::ranges::all_of(threads_, [&](const Thread& t) { return !t.holds || gapOf(t) <= closedWithin; });
    seamsClosed_ = allClosed || time_ - drawnInAt_ >= givingUpAfter;
    if (!seamsClosed_) return;
    markDraped();
    if (!allClosed) listOpenSeams();
}

void Cloth::sewAgain() {
    seamsClosed_ = false;
    drawnInAt_ = -1.0;
    open_.clear();
}

void Cloth::keepClosedSeams() {
    for (Thread& thread : threads_)
        if (gapOf(thread) <= closedWithin) thread.left = 0.0;
    checkTheSeams();
}

void Cloth::markDraped() {
    for (std::size_t i = 0; i < at_.size(); ++i)
        if (out_[panelOf_[i]] == 0) draped_[i] = 1;
}

void Cloth::listOpenSeams() {
    open_.clear();
    for (const Thread& thread : threads_) {
        if (!thread.holds || gapOf(thread) <= joinedWithin) continue;
        if (std::ranges::find(open_, thread.seam, &OpenSeam::seam) == open_.end()) open_.push_back({thread.seam});
    }
    measureOpenSeams();
}

// Run after every step: with no seam open, as is usual, it costs nothing.
void Cloth::measureOpenSeams() {
    for (OpenSeam& open : open_) {
        open.widest = 0.0;
        for (const Thread& thread : threads_)
            if (thread.holds && thread.seam == open.seam) open.widest = std::max(open.widest, gapOf(thread));
    }
    std::erase_if(open_, [](const OpenSeam& open) { return open.widest <= joinedWithin; });
}

//----------------------------------------------------------------------------
// A cloth made from an earlier one: carried over to a pattern that has
// changed, or brought back as it was.

namespace {

// Finds, for a spot on a panel, the triangle of a mesh it lies in, and how
// its three corners share it (weights adding up to one). Off the mesh, it is
// the nearest triangle, and the weights carry on beyond it.
class Locator {
public:
    explicit Locator(const PanelMesh& mesh) : mesh_(mesh) {
        if (mesh.points.empty() || mesh.triangles.empty()) return;
        box_ = *bounds(mesh.points);
        // About two triangles to a cell.
        const Vec2 size = box_.max - box_.min;
        const double area = std::max(size.x * size.y, 1e-9);
        cell_ = std::max(std::sqrt(area / static_cast<double>(mesh.triangles.size())) * 1.5, 1e-6);
        columns_ = std::clamp(static_cast<int>(size.x / cell_) + 1, 1, 2000);
        rows_ = std::clamp(static_cast<int>(size.y / cell_) + 1, 1, 2000);
        cells_.resize(static_cast<std::size_t>(columns_) * rows_);
        for (std::size_t t = 0; t < mesh.triangles.size(); ++t) {
            const auto& corners = mesh.triangles[t];
            Bounds around{mesh.points[corners[0]], mesh.points[corners[0]]};
            for (const uint32_t c : corners) around.include(mesh.points[c]);
            for (int row = rowOf(around.min.y); row <= rowOf(around.max.y); ++row)
                for (int column = columnOf(around.min.x); column <= columnOf(around.max.x); ++column)
                    cells_[static_cast<std::size_t>(row) * columns_ + column].push_back(static_cast<uint32_t>(t));
        }
    }

    // A spot as the corners of a triangle share it.
    struct Found {
        std::array<uint32_t, 3> corners{};
        std::array<double, 3> weight{1.0, 0.0, 0.0};
        bool inside = false;  // in a triangle of the mesh, not beyond the nearest
        // A value at the spot, from the values at the mesh's points.
        constexpr Vec3 blend(const Vec3* values) const { return values[corners[0]] * weight[0] + values[corners[1]] * weight[1] + values[corners[2]] * weight[2]; }
    };
    Found find(Vec2 spot) const {
        if (cells_.empty()) return {};
        if (spot.x >= box_.min.x && spot.x <= box_.max.x && spot.y >= box_.min.y && spot.y <= box_.max.y)
            for (const uint32_t t : cells_[static_cast<std::size_t>(rowOf(spot.y)) * columns_ + columnOf(spot.x)]) {
                const std::array<double, 3> weight = weights(t, spot);
                if (weight[0] >= -1e-9 && weight[1] >= -1e-9 && weight[2] >= -1e-9) return {mesh_.triangles[t], weight, true};
            }
        // Off the mesh (or in a hole): the triangle that comes nearest.
        double nearest = 1e300;
        uint32_t closest = 0;
        for (std::size_t t = 0; t < mesh_.triangles.size(); ++t) {
            const auto& c = mesh_.triangles[t];
            const double away = std::min({distanceToSegment(spot, mesh_.points[c[0]], mesh_.points[c[1]]), distanceToSegment(spot, mesh_.points[c[1]], mesh_.points[c[2]]),
                                          distanceToSegment(spot, mesh_.points[c[2]], mesh_.points[c[0]])});
            if (away < nearest) {
                nearest = away;
                closest = static_cast<uint32_t>(t);
            }
        }
        return {mesh_.triangles[closest], weights(closest, spot)};
    }

private:
    int columnOf(double x) const { return std::clamp(static_cast<int>((x - box_.min.x) / cell_), 0, columns_ - 1); }
    int rowOf(double y) const { return std::clamp(static_cast<int>((y - box_.min.y) / cell_), 0, rows_ - 1); }
    // How the corners of a triangle share a point; all to the first for one with no area.
    std::array<double, 3> weights(uint32_t t, Vec2 p) const {
        const auto& c = mesh_.triangles[t];
        const Vec2 a = mesh_.points[c[0]], b = mesh_.points[c[1]], d = mesh_.points[c[2]];
        const double whole = cross(b - a, d - a);
        if (std::abs(whole) < 1e-14) return {1.0, 0.0, 0.0};
        const double second = cross(p - a, d - a) / whole, third = cross(b - a, p - a) / whole;
        return {1.0 - second - third, second, third};
    }
    const PanelMesh& mesh_;
    Bounds box_;
    double cell_ = 1.0;
    int columns_ = 0, rows_ = 0;
    std::vector<std::vector<uint32_t>> cells_;
};

} // namespace

Cloth Cloth::resumed(const ClothMesh& mesh, const Placement& positions, double time, bool sewn, const std::vector<uint32_t>& draped) {
    Cloth cloth(mesh, positions);
    cloth.takeOffWhatIsShown();
    cloth.time_ = time;
    std::ranges::fill(cloth.put_, Put::Carried);
    if (sewn) {
        for (Thread& thread : cloth.threads_) thread.left = 0.0;
        cloth.seamsClosed_ = true;
        cloth.markDraped();
        cloth.listOpenSeams();  // sewn as far as it got: what is open was given up on
    } else {
        for (const uint32_t panel : draped) cloth.drape(panel);
        if (cloth.drawnInAt_ >= 0.0) cloth.drawnInAt_ = time;  // the threads were drawn in just now, not at time zero
    }
    return cloth;
}

Cloth Cloth::carried(const ClothMesh& mesh, const std::vector<Moved>& moved) const {
    Cloth cloth = *this;
    cloth.letGo();  // a hand holds it again where the simulation says
    for (const Moved& m : moved) {
        const auto found = std::ranges::find(mesh.panels, m.panel, &PanelMesh::panel);
        if (found == mesh.panels.end()) continue;
        const auto p = static_cast<std::size_t>(found - mesh.panels.begin());
        cloth.put_[p] = Put::Carried;
        for (Waiting& kept : cloth.waiting_)
            if (kept.mesh.panel == m.panel)
                for (Vec3& at : kept.at) at = m.motion(at);
        if (cloth.firstOf_[p] == none) continue;
        const std::size_t first = cloth.firstOf_[p], end = first + found->points.size();
        for (std::size_t i = first; i < end; ++i) {
            cloth.at_[i] = m.motion(cloth.at_[i]);
            cloth.before_[i] = m.motion(cloth.before_[i]);
            cloth.speed_[i] = m.motion.turned(cloth.speed_[i]);
            if (i < cloth.stepFrom_.size()) cloth.stepFrom_[i] = m.motion(cloth.stepFrom_[i]);
        }
    }
    cloth.pressPleats();
    cloth.show();
    // The seams are drawn in anew, as continued() draws them: a stitch whose two sides are together is closed.
    for (Thread& thread : cloth.threads_) thread.left = cloth.gapOf(thread);
    cloth.sewAgain();
    cloth.keepClosedSeams();
    return cloth;
}

Cloth Cloth::continued(const ClothMesh& mesh, const Placement& arrangedNow, const Cloth& before, const ClothMesh& beforeMesh,
                       const std::vector<Moved>& moved) {
    // The same mesh, its panels only carried through space and none bent by a new wrap: what holds the cloth
    // together is as it was, so only the carried panels' particles move, as a whole, drape and all. Making it
    // all again would take as long as starting the cloth, on every step of a drag.
    const bool onlyCarried = &mesh == &beforeMesh && before.firstOf_.size() == mesh.panels.size() &&
                             std::ranges::none_of(moved, [](const Moved& m) { return m.motion.before.wrap != m.motion.after.wrap; });
    if (onlyCarried) return before.carried(mesh, moved);

    // Where every particle starts, and how fast it is moving.
    Placement start = arrangedNow;
    start.resize(mesh.panels.size());
    std::vector<std::vector<Vec3>> speed(mesh.panels.size());
    std::vector<Waiting> waiting;
    std::vector<uint32_t> draped;  // the panels whose cloth is draped
    std::vector<Put> put(mesh.panels.size(), Put::Arranged);
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const PanelMesh& panel = mesh.panels[p];
        speed[p].assign(panel.points.size(), Vec3{});
        const auto motion = std::ranges::find(moved, panel.panel, &Moved::panel);
        // The same panel's cloth: in the cloth so far, or else what has waited
        // since it last had some, or else none.
        const PanelMesh* was = nullptr;
        const Vec3* wasAt = nullptr;
        const Vec3* wasSpeed = nullptr;  // none: it has waited, at rest
        bool wasDraped = false;
        bool wasJustNow = false;  // in the cloth so far, not waiting
        const auto earlier = std::ranges::find(beforeMesh.panels, panel.panel, &PanelMesh::panel);
        const auto old = static_cast<std::size_t>(earlier - beforeMesh.panels.begin());
        if (old < beforeMesh.panels.size() && old < before.firstOf_.size() && before.firstOf_[old] != none) {
            was = &*earlier;
            wasAt = before.at_.data() + before.firstOf_[old];
            wasSpeed = before.speed_.data() + before.firstOf_[old];
            wasDraped = before.draped_[before.firstOf_[old]] != 0;
            wasJustNow = true;
            put[p] = motion == moved.end() ? before.put_[old] : Put::Carried;
        } else {
            const auto kept = std::ranges::find(before.waiting_, panel.panel, [](const Waiting& w) { return w.mesh.panel; });
            if (kept != before.waiting_.end()) {
                was = &kept->mesh;
                wasAt = kept->at.data();
                wasDraped = kept->draped;
                put[p] = Put::Carried;
            }
        }
        // The other pieces of its whole in the cloth so far: a spot it did not have, or has only in cloth that
        // waited, is where the piece that had it hangs now, as when a cut is switched off or on again. The
        // pieces lie in the whole's flat coordinates, as the panel does.
        struct Piece {
            const PanelMesh* mesh;
            const Vec3* at;
            const Vec3* speed;
            bool draped = false;
            std::optional<Locator> locator{};  // made when first asked
        };
        std::vector<Piece> pieces;
        if (motion == moved.end())
            for (std::size_t q = 0; q < beforeMesh.panels.size() && q < before.firstOf_.size(); ++q) {
                const PanelMesh& other = beforeMesh.panels[q];
                if (other.panel == panel.panel || other.whole != panel.whole || before.firstOf_[q] == none) continue;
                pieces.push_back({&other, before.at_.data() + before.firstOf_[q], before.speed_.data() + before.firstOf_[q], before.draped_[before.firstOf_[q]] != 0});
            }
        if (!was && pieces.empty()) continue;  // new cloth, where it is arranged
        if (!was) {
            put[p] = Put::Carried;
            wasDraped = std::ranges::any_of(pieces, &Piece::draped);
        }
        if (panel.triangles.empty()) {  // no cloth for now: what it had waits
            if (!was) continue;
            Waiting& kept = waiting.emplace_back(*was, std::vector<Vec3>(wasAt, wasAt + was->points.size()), wasDraped);
            if (motion != moved.end())
                for (Vec3& at : kept.at) at = motion->motion(at);
            continue;
        }
        if (start[p].size() != panel.points.size()) continue;
        if (wasDraped) draped.push_back(static_cast<uint32_t>(p));
        std::optional<Locator> locator;
        if (was) locator.emplace(*was);
        // Spots are matched relative to the anchor, which moves with the
        // panel's sewn edges: a longer skirt keeps its waist and grows at the hem.
        const Vec2 shift = was ? was->anchor - panel.anchor : Vec2{};
        // A new wrap bends the panel itself, which no motion through space does:
        // each particle goes where the new arrangement puts its spot, plus how
        // far it hung from where the old arrangement put it.
        std::vector<Vec3> arrangedBefore;
        if (motion != moved.end() && motion->motion.before.wrap != motion->motion.after.wrap) arrangedBefore = arrangedPanel(motion->motion.before, *was);
        for (std::size_t i = 0; i < panel.points.size(); ++i) {
            const Vec2 spot = panel.points[i] + shift;
            Locator::Found found;
            const Vec3* fromAt = wasAt;
            const Vec3* fromSpeed = wasSpeed;
            if (locator) found = locator->find(spot);
            if (!locator || !found.inside || !wasJustNow) {
                // In the piece that has it; with no cloth of its own, beyond the last piece's if none has it.
                for (std::size_t k = 0; k < pieces.size(); ++k) {
                    Piece& piece = pieces[k];
                    if (!piece.locator) piece.locator.emplace(*piece.mesh);
                    const Locator::Found there = piece.locator->find(spot);
                    if (!there.inside && (locator || k + 1 < pieces.size())) continue;
                    found = there;
                    fromAt = piece.at;
                    fromSpeed = piece.speed;
                    break;
                }
            }
            start[p][i] = found.blend(fromAt);
            if (fromSpeed) speed[p][i] = found.blend(fromSpeed);
            if (motion == moved.end()) continue;
            if (arrangedBefore.empty()) {
                start[p][i] = motion->motion(start[p][i]);
            } else {
                start[p][i] = arrangedNow[p][i] + motion->motion.turned(start[p][i] - found.blend(arrangedBefore.data()));
            }
            speed[p][i] = motion->motion.turned(speed[p][i]);
        }
    }
    Cloth cloth(mesh, start, before.behaviour_);
    for (std::size_t p = 0; p < mesh.panels.size(); ++p)
        if (cloth.firstOf_[p] != none) std::ranges::copy(speed[p], cloth.speed_.begin() + cloth.firstOf_[p]);
    cloth.time_ = before.time_;
    cloth.waiting_ = std::move(waiting);
    for (const uint32_t panel : draped) cloth.drape(panel);
    cloth.put_ = std::move(put);
    cloth.keepClosedSeams();
    return cloth;
}

} // namespace twintailor::sim
