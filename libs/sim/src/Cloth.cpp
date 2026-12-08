#include "twintailor/sim/Cloth.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <numbers>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "Arranging.h"
#include "ClothShared.h"

namespace twintailor::sim {

namespace {

// How far cloth turned right back at a fold stands off itself, for each cm from the fold.
constexpr double leansAtAFold = 0.05;

// cm: how far apart layers sewn through by a seam are kept where they are sewn.
constexpr double togetherAtASeam = 0.02;

// How firmly the two folds of a pleat fitted to the hips are pressed, as Crease::hold says it.
constexpr double pressedFoldHold = 0.5;

// Whether each of a point's numbers is one.
bool somewhere(const Vec3& point) { return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z); }

// Whether two panels' pleats are the same pleats: those of pieces cut from one pleated panel.
bool samePleat(const Pleat& a, const Pleat& b) { return a.layer == b.layer && length(a.start - b.start) < 1e-6 && length(a.end - b.end) < 1e-6; }

} // namespace

Cloth::Cloth(const ClothMesh& mesh, const Placement& start, Behaviour behaviour) : behaviour_(behaviour) {
    firstOf_.assign(mesh.panels.size(), none);
    positions_.resize(mesh.panels.size());
    std::vector<double> masses;
    foldsWith_.resize(mesh.panels.size());
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const auto samePleats = [&](const PanelMesh& a, const PanelMesh& b) {
            return !a.pleats.empty() && a.pleats.size() == b.pleats.size() && std::ranges::equal(a.pleats, b.pleats, samePleat);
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

        // Where each point lies with the pleats folded, and how far in front: two particles that lie together
        // there, as far in front, do not push apart; two that lie together one in front of the other are kept
        // in that order (Cloth::keepInOrder).
        const bool pleated = !panel.pleats.empty();
        const std::vector<double> out = standingOut(panel);
        for (std::size_t i = 0; i < panel.points.size(); ++i) {
            worn_.push_back(pleated ? laidFolded(panel.pleats, panel.points[i], panel.thickness).at : panel.points[i]);
            standing_.push_back(out[i]);
        }

        // A particle weighs a third of each triangle it is a corner of.
        std::vector<double> mass(panel.points.size(), 0.0);
        // Each side of a triangle keeps its flat length. A side shared by two triangles also keeps their far
        // corners apart, which resists folding, or is a crease, which turns them as it is pressed.
        const auto link = [&](std::vector<Link>& links, uint32_t a, uint32_t b) { links.push_back({first + a, first + b, length(panel.points[b] - panel.points[a])}); };
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> farCorner;
        // A crease's side, by its two particles: which line it is on; and the triangle first seen along it. The
        // lines are the panel's creases and, for pleats fitted to the hips, each pleat's visible fold, turned
        // right back to the back of the cloth, and its inner fold, turned right back to the front.
        std::vector<CreaseLine> lines = panel.creases;
        std::vector<double> apart(lines.size(), panel.layerGap);  // how far apart the layers each line folds lie
        std::vector<bool> round(lines.size(), false);             // whether each is a line of a round fold
        std::map<std::pair<uint32_t, uint32_t>, std::size_t> creased;
        for (const sim::Hinge& hinge : panel.hinges) creased.emplace(std::minmax(hinge.a, hinge.b), hinge.crease);
        for (std::size_t k = 0; k < panel.pleats.size(); ++k) {
            const Pleat& pleat = panel.pleats[k];
            const std::size_t visible = lines.size(), inner = visible + 1;
            lines.push_back({pleat.start, pleat.farStart, -180.0, -180.0, pressedFoldHold, false});
            lines.push_back({pleat.start, pleat.farStart, 180.0, 180.0, pressedFoldHold, false});
            apart.insert(apart.end(), 2, pressedLayer(panel.thickness));
            round.insert(round.end(), 2, false);
            // Where a fold is round the cloth is turned a third of the way at each of its three lines; it goes
            // round the fold, and its layers stand apart by that alone.
            lines.push_back({pleat.start, pleat.farStart, -60.0, -60.0, pressedFoldHold, false});
            lines.push_back({pleat.start, pleat.farStart, 60.0, 60.0, pressedFoldHold, false});
            apart.insert(apart.end(), 2, 0.0);
            round.insert(round.end(), 2, true);
            for (const sim::Hinge& side : panel.roundFolds)
                if (side.crease / 2 == k) creased.emplace(std::minmax(side.a, side.b), visible + 2 + side.crease % 2);
            for (const std::array<uint32_t, 3>& t : panel.triangles)
                for (int i = 0; i < 3; ++i) {
                    const uint32_t from = t[i], to = t[(i + 1) % 3];
                    const PleatHere a = pleatHere(pleat, panel.points[from]), b = pleatHere(pleat, panel.points[to]);
                    const auto both = [&](double share) { return std::abs(a.from - share * a.wide) <= onALine && std::abs(b.from - share * b.wide) <= onALine; };
                    if (both(pleat.foldAtStart ? 0.0 : 1.0)) creased.emplace(std::minmax(from, to), visible);
                    else if (both(0.5)) creased.emplace(std::minmax(from, to), inner);
                }
        }
        std::map<std::pair<uint32_t, uint32_t>, std::array<uint32_t, 3>> firstAlong;
        for (const std::array<uint32_t, 3>& t : panel.triangles) {
            const Vec2 a = panel.points[t[0]], b = panel.points[t[1]], c = panel.points[t[2]];
            const double area = std::abs(cross(b - a, c - a)) / 2.0;
            for (const uint32_t corner : t) mass[corner] += area * behaviour_.weight / 3.0;
            // Cloth turned over as it is worn, as a pleat's first layer under its face: its front faces the back.
            const Vec2 wa = worn_[first + t[0]], wb = worn_[first + t[1]], wc = worn_[first + t[2]];
            faces_.push_back({first + t[0], first + t[1], first + t[2]});
            turnedOver_.push_back(pleated && cross(wb - wa, wc - wa) * cross(b - a, c - a) < 0.0 ? 1 : 0);
            for (int i = 0; i < 3; ++i) {
                const uint32_t from = t[i], to = t[(i + 1) % 3], far = t[(i + 2) % 3];
                const auto side = std::minmax(from, to);
                const auto seen = farCorner.find(side);
                if (seen == farCorner.end()) {
                    farCorner.emplace(side, far);
                    if (creased.contains(side)) firstAlong[side] = {from, to, far};
                    link(edges_, from, to);
                } else {
                    const auto crease = creased.find(side);
                    if (crease != creased.end() && lines[crease->second].hold > 0.0) {
                        const std::array<uint32_t, 3>& along = firstAlong[side];  // the first triangle's side, its far corner on the left
                        const CreaseLine& line = lines[crease->second];
                        // Folded, the two layers lie a layer apart and the crease between them: its two triangles lean
                        // a little short of the full turn, as far as the far corners stand from the line.
                        const Vec2 sideFrom = panel.points[along[0]], sideTo = panel.points[along[1]];
                        const double stands = (std::abs(cross(sideTo - sideFrom, panel.points[along[2]] - sideFrom)) + std::abs(cross(sideTo - sideFrom, panel.points[far] - sideFrom))) /
                                              (2.0 * std::max(length(sideTo - sideFrom), 1e-9));
                        const double turned = line.angleAt((sideFrom + sideTo) * 0.5);  // as far as the crease is open there
                        const double whole = std::abs(radians(turned));
                        const double leans = 2.0 * std::atan2(apart[crease->second] / 2.0 * std::sin(whole / 2.0), std::max(stands, 1e-9));
                        const double turn = std::copysign(std::max(whole - leans, 0.0), turned);
                        hinges_.push_back({first + along[0], first + along[1], first + along[2], first + far, turn, line.hold, 0.0, round[crease->second]});
                    } else {
                        link(folds_, seen->second, far);
                    }
                    seen->second = none;  // a side of two triangles is not on the outline
                }
            }
        }
        masses.insert(masses.end(), mass.begin(), mass.end());
    }
    tackPressedPleats(mesh);
    sewThroughPleats(mesh);
    for (const double m : masses) lightness_.push_back(m > 0.0 ? 1.0 / m : 0.0);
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
    checkTheSeams();
    findAlone();
    if (!edges_.empty()) {
        // Not the short sides at the lines beside a round fold: they say nothing of how far apart the cloth's
        // particles are.
        std::vector<bool> besideAFold(at_.size(), false);
        for (std::size_t p = 0; p < mesh.panels.size(); ++p)
            if (firstOf_[p] != none)
                for (const sim::Hinge& side : mesh.panels[p].roundFolds) besideAFold[firstOf_[p] + side.a] = besideAFold[firstOf_[p] + side.b] = true;
        std::vector<double> lengths;
        lengths.reserve(edges_.size());
        for (const Link& edge : edges_)
            if (!besideAFold[edge.a] && !besideAFold[edge.b]) lengths.push_back(edge.rest);
        if (lengths.empty()) lengths.push_back(edges_.front().rest);
        const auto median = lengths.begin() + std::ssize(lengths) / 2;
        std::ranges::nth_element(lengths, median);
        apart_ = 0.6 * *median + thickerThanHeld();
        side_ = *median;
    }
    findLayers();
}

bool Cloth::nextTo(uint32_t particle, uint32_t face) const {
    return std::ranges::any_of(faces_[face], [&](uint32_t corner) {
        const Vec2 between = flat_[corner] - flat_[particle];
        return panelOf_[corner] == panelOf_[particle] && dot(between, between) < 1.44 * side_ * side_;
    });
}

void Cloth::findLayers() {
    std::map<std::pair<uint32_t, uint32_t>, std::array<uint32_t, 2>> bySide;
    for (std::size_t k = 0; k < faces_.size(); ++k)
        for (int c = 0; c < 3; ++c) {
            const auto side = std::minmax(faces_[k][(c + 1) % 3], faces_[k][(c + 2) % 3]);
            auto [at, made] = bySide.try_emplace(side, std::array{none, none});
            at->second[at->second[0] == none ? 0 : 1] = static_cast<uint32_t>(k);
        }
    for (const Hinge& hinge : hinges_) bySide[std::minmax(hinge.a, hinge.b)] = {none, none};
    besideFace_.assign(faces_.size(), {none, none, none});
    for (std::size_t k = 0; k < faces_.size(); ++k)
        for (int c = 0; c < 3; ++c) {
            const std::array<uint32_t, 2>& two = bySide.at(std::minmax(faces_[k][(c + 1) % 3], faces_[k][(c + 2) % 3]));
            besideFace_[k][c] = two[0] == k ? two[1] : two[0];
        }
    // In the pattern with its pleats folded, each particle of pleated cloth lies over or under the triangles of
    // the other layers there: looked for in square cells of their places then, by pieces that fold together.
    inOrder_.clear();
    if (!behaviour_.collidesWithItself) return;
    const double together = 0.5 * pressedLayer(thickness_);  // two that lie less far one in front of the other lie together
    constexpr double cell = 2.0;
    using Cell = std::pair<std::int64_t, std::int64_t>;
    const auto cellOf = [](Vec2 p) { return Cell{static_cast<std::int64_t>(std::floor(p.x / cell)), static_cast<std::int64_t>(std::floor(p.y / cell))}; };
    std::map<std::pair<uint32_t, Cell>, std::vector<uint32_t>> cells;  // by the first of the pieces that fold together
    for (std::size_t k = 0; k < faces_.size(); ++k) {
        const std::array<uint32_t, 3>& t = faces_[k];
        const uint32_t group = foldsWith_[panelOf_[t[0]]];
        const Vec2 a = worn_[t[0]], b = worn_[t[1]], c = worn_[t[2]];
        const Cell low = cellOf({std::min({a.x, b.x, c.x}), std::min({a.y, b.y, c.y})}), high = cellOf({std::max({a.x, b.x, c.x}), std::max({a.y, b.y, c.y})});
        for (std::int64_t x = low.first; x <= high.first; ++x)
            for (std::int64_t y = low.second; y <= high.second; ++y) cells[{group, {x, y}}].push_back(static_cast<uint32_t>(k));
    }
    // A seam holds where it sews all the layers it goes through, on one line: their order there is the seam's.
    std::vector<bool> sewn(at_.size(), false);
    for (const Thread& thread : threads_) sewn[thread.a] = sewn[thread.b] = true;
    for (uint32_t i = 0; i < at_.size(); ++i) {
        if (sewn[i]) continue;
        const uint32_t group = foldsWith_[panelOf_[i]];
        const auto in = cells.find({group, cellOf(worn_[i])});
        if (in == cells.end()) continue;
        // Only the next layer in front and the next behind: those further off are kept in order by them.
        std::array<InOrder, 2> next{InOrder{i, none, std::numeric_limits<double>::infinity()},
                                    InOrder{i, none, -std::numeric_limits<double>::infinity()}};
        for (const uint32_t k : in->second) {
            const std::array<uint32_t, 3>& t = faces_[k];
            if (std::ranges::contains(t, i)) continue;
            const Vec2 a = worn_[t[0]], b = worn_[t[1]], c = worn_[t[2]], p = worn_[i];
            const double whole = cross(b - a, c - a);
            if (std::abs(whole) < 1e-12) continue;
            const double u = cross(b - p, c - p) / whole, v = cross(c - p, a - p) / whole, w = 1.0 - u - v;
            if (u < -1e-9 || v < -1e-9 || w < -1e-9) continue;
            const double inFront = standing_[i] - (u * standing_[t[0]] + v * standing_[t[1]] + w * standing_[t[2]]);
            if (std::abs(inFront) < together) continue;
            InOrder& nearest = next[inFront > 0.0 ? 0 : 1];
            // Layers that a fold joins come together at it: near the fold they are kept no further apart than
            // cloth turned right back there stands off itself.
            double fromFace = std::numeric_limits<double>::infinity();
            if (panelOf_[t[0]] == panelOf_[i])
                for (const uint32_t corner : t) fromFace = std::min(fromFace, length(flat_[corner] - flat_[i]));
            // A seam brings the layers it goes through together: at it they keep their order and no more.
            if (std::ranges::any_of(t, [&](uint32_t corner) { return sewn[corner]; })) fromFace = std::min(fromFace, togetherAtASeam / leansAtAFold);
            const double apart = std::copysign(std::min(std::abs(inFront), leansAtAFold * fromFace), inFront);
            if (std::abs(inFront) < std::abs(nearest.inFront)) nearest = {i, k, apart};
        }
        for (const InOrder& pair : next)
            if (pair.face != none) inOrder_.push_back(pair);
    }
}

// A pleat fitted to the hips is sewn shut from the pleated edge down to its hip line, through all its layers: each
// particle of the line where its cloth comes out under the fold is tacked to the visible fold over it, two layers
// behind, at the same height. The line may be in another piece cut from the same panel.
void Cloth::tackPressedPleats(const ClothMesh& mesh) {
    // The particles of each panel's lines, by how far down from the pleated edge.
    struct OnLine {
        double down;
        uint32_t particle;
    };
    const auto lineOf = [&](std::size_t p, const Pleat& pleat, bool fold) {
        std::vector<OnLine> line;
        const PanelMesh& panel = mesh.panels[p];
        const bool atStart = fold == pleat.foldAtStart;
        for (uint32_t i = 0; i < panel.points.size(); ++i) {
            const PleatHere here = pleatHere(pleat, panel.points[i]);
            if (std::abs(here.from - (atStart ? 0.0 : here.wide)) <= onALine) line.push_back({here.down, firstOf_[p] + i});
        }
        std::ranges::sort(line, {}, &OnLine::down);
        return line;
    };
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        if (firstOf_[p] == none) continue;
        for (const Pleat& pleat : mesh.panels[p].pleats) {
            const PleatHere top = pleatHere(pleat, pleat.start);
            if (!top.fitted) continue;
            const double hipDown = pleatHere(pleat, pleat.hipStart).down;
            const std::vector<OnLine> laidOn = lineOf(p, pleat, false);
            if (laidOn.empty()) continue;
            std::vector<OnLine> fold;
            for (std::size_t q = 0; q < mesh.panels.size() && fold.size() < 2; ++q) {
                if (firstOf_[q] == none || foldsWith_[q] != foldsWith_[p]) continue;
                if (std::ranges::any_of(mesh.panels[q].pleats, [&](const Pleat& other) { return samePleat(other, pleat); })) fold = lineOf(q, pleat, true);
            }
            if (fold.size() < 2) continue;
            // Two layers behind, and half a layer to spare: the layers between are kept apart no less than that,
            // and the tack does not hold them tighter than they lie where the cloth curves.
            // A round fold stands out over its layers by the round it goes: its own line is that much further off.
            const double behind = 2.5 * pressedLayer(mesh.panels[p].thickness) + pleat.round;
            for (const OnLine& on : laidOn) {
                if (on.down > hipDown + onALine) continue;
                const auto after = std::ranges::lower_bound(fold, on.down, {}, &OnLine::down);
                const OnLine& a = after == fold.begin() ? fold[0] : after == fold.end() ? fold[fold.size() - 2] : *(after - 1);
                const OnLine& b = after == fold.begin() ? fold[1] : after == fold.end() ? fold.back() : *after;
                const double span = b.down - a.down;
                const double share = span > 1e-12 ? std::clamp((on.down - a.down) / span, 0.0, 1.0) : 0.0;
                tacks_.push_back({on.particle, {a.particle, b.particle}, share, behind});
            }
        }
    }
}

// A seam along a pleated edge goes through every layer of its pleats: the cloth a pleat hides there is sewn to the
// edge where it lies with the pleat folded, between the two particles of the edge outside the pleats that it lies
// between then, as many layers behind as a pleat has. Only where the pleat's lines are sewn at the edge: with no
// seam there nothing holds the pleat.
void Cloth::sewThroughPleats(const ClothMesh& mesh) {
    std::vector<bool> sewn(at_.size(), false);
    for (const Stitch& stitch : mesh.stitches) {
        if (stitch.panelA >= firstOf_.size() || stitch.panelB >= firstOf_.size() || firstOf_[stitch.panelA] == none || firstOf_[stitch.panelB] == none) continue;
        sewn[firstOf_[stitch.panelA] + stitch.pointA] = sewn[firstOf_[stitch.panelB] + stitch.pointB] = true;
    }
    struct OnEdge {
        double along;  // where it lies along the edge with the pleats folded
        uint32_t particle;
    };
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const PanelMesh& panel = mesh.panels[p];
        if (firstOf_[p] == none || panel.pleats.empty()) continue;
        const double behind = 2.0 * pressedLayer(panel.thickness);
        for (const Pleat& pleat : panel.pleats) {
            const Vec2 along = pleatHere(pleat, pleat.start).along;
            // The particles on this pleat's edge, of every piece that folds with the panel: those outside the pleats
            // of the edge, which the seam sews, and those this pleat hides.
            std::vector<OnEdge> outside, hidden;
            bool held = false;
            for (std::size_t q = 0; q < mesh.panels.size(); ++q) {
                if (firstOf_[q] == none || foldsWith_[q] != foldsWith_[p]) continue;
                for (uint32_t i = 0; i < mesh.panels[q].points.size(); ++i) {
                    const Vec2 point = mesh.panels[q].points[i];
                    const PleatHere here = pleatHere(pleat, point);
                    if (std::abs(here.down) > onALine) continue;
                    const uint32_t particle = firstOf_[q] + i;
                    const OnEdge on{dot(worn_[particle], along), particle};
                    if (here.from > onALine && here.from < here.wide - onALine) {
                        if (q == p) hidden.push_back(on);
                        continue;
                    }
                    if (std::abs(here.from) <= onALine || std::abs(here.from - here.wide) <= onALine) held = held || sewn[particle];
                    const bool inAnother = std::ranges::any_of(mesh.panels[q].pleats, [&](const Pleat& other) {
                        const PleatHere there = pleatHere(other, point);
                        return std::abs(there.down) <= onALine && there.from > onALine && there.from < there.wide - onALine;
                    });
                    if (!inAnother && sewn[particle]) outside.push_back(on);
                }
            }
            if (!held || outside.size() < 2) continue;
            std::ranges::sort(outside, {}, &OnEdge::along);
            for (const OnEdge& on : hidden) {
                const auto after = std::ranges::lower_bound(outside, on.along, {}, &OnEdge::along);
                const OnEdge& a = after == outside.begin() ? outside[0] : after == outside.end() ? outside[outside.size() - 2] : *(after - 1);
                const OnEdge& b = after == outside.begin() ? outside[1] : after == outside.end() ? outside.back() : *after;
                const double span = b.along - a.along;
                const double share = span > 1e-12 ? std::clamp((on.along - a.along) / span, 0.0, 1.0) : 0.0;
                tacks_.push_back({on.particle, {a.particle, b.particle}, share, behind});
            }
        }
    }
}

void Cloth::show() {
    for (std::size_t p = 0; p < firstOf_.size(); ++p)
        if (firstOf_[p] != none) std::copy_n(at_.begin() + firstOf_[p], positions_[p].size(), positions_[p].begin());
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
    const std::optional<uint32_t> particle = particleAt(panel, point);
    if (!particle || out_[panel] || !somewhere(to)) return;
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
