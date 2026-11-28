#include "twintailor/sim/Cloth.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <utility>

#include "Arranging.h"
#include "twintailor/sim/Normals.h"  // joinedWithin: how wide a seam can be and still look closed

namespace twintailor::sim {

namespace {

constexpr uint32_t none = 0xFFFFFFFFU;
constexpr double outOfReach = std::numeric_limits<double>::infinity();  // a body too far to be met this step
constexpr double stepSeconds = 1.0 / 60.0;  // how far Cloth::step moves time on
constexpr int subSteps = 30;
constexpr double gravity = 981.0;     // cm per second squared
constexpr double seamSpeed = 40.0;    // cm per second: how fast a stitch's thread is drawn in
constexpr double neighbourly = 2.1;        // particles closer than this many collision distances in the flat pattern do not collide
constexpr double closedWithin = 0.2;   // cm: a stitch this short is closed
constexpr double leadSpeed = 300.0;    // cm per second: how fast a held particle follows the hand
constexpr double givingUpAfter = 3.0;  // seconds after the last thread is drawn in, a stitch that will not close is left as it is
constexpr double heldWhileSewing = 0.03;  // how much of its weight cloth feels while its seams are closing
constexpr double topSpeed = 600.0;    // cm per second: nothing moves faster than this

// Whether each of a point's numbers is one.
bool somewhere(const Vec3& point) { return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z); }

} // namespace

Cloth::Cloth(const ClothMesh& mesh, const Placement& start, Fabric fabric) : fabric_(fabric) {
    firstOf_.assign(mesh.panels.size(), none);
    positions_.resize(mesh.panels.size());
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const PanelMesh& panel = mesh.panels[p];
        if (p >= start.size() || start[p].size() != panel.points.size() || panel.triangles.empty()) continue;
        const auto first = static_cast<uint32_t>(at_.size());
        firstOf_[p] = first;
        at_.insert(at_.end(), start[p].begin(), start[p].end());
        panelOf_.insert(panelOf_.end(), panel.points.size(), static_cast<uint32_t>(p));
        flat_.insert(flat_.end(), panel.points.begin(), panel.points.end());
        positions_[p] = start[p];

        // A particle weighs a third of each triangle it is a corner of.
        std::vector<double> mass(panel.points.size(), 0.0);
        // Each side of a triangle keeps its flat length. A side shared by two
        // triangles also keeps their far corners apart, which resists folding.
        std::map<std::pair<uint32_t, uint32_t>, uint32_t> farCorner;
        for (const std::array<uint32_t, 3>& t : panel.triangles) {
            const Vec2 a = panel.points[t[0]], b = panel.points[t[1]], c = panel.points[t[2]];
            const double area = std::abs(cross(b - a, c - a)) / 2.0;
            for (const uint32_t corner : t) mass[corner] += area * fabric_.weight / 3.0;
            for (int i = 0; i < 3; ++i) {
                const uint32_t from = t[i], to = t[(i + 1) % 3], far = t[(i + 2) % 3];
                const auto side = std::minmax(from, to);
                const auto seen = farCorner.find(side);
                if (seen == farCorner.end()) {
                    farCorner.emplace(side, far);
                    edges_.push_back({first + from, first + to, length(panel.points[to] - panel.points[from])});
                } else {
                    folds_.push_back({first + seen->second, first + far, length(panel.points[far] - panel.points[seen->second])});
                }
            }
        }
        for (const double m : mass) lightness_.push_back(m > 0.0 ? 1.0 / m : 0.0);
    }
    before_ = at_;
    speed_.assign(at_.size(), Vec3{});
    own_ = lightness_;
    out_.assign(mesh.panels.size(), 0);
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
    // layer's particles cannot slip between another's.
    checkTheSeams();
    findAlone();
    if (!edges_.empty()) {
        std::vector<double> lengths;
        lengths.reserve(edges_.size());
        for (const Link& edge : edges_) lengths.push_back(edge.rest);
        const auto median = lengths.begin() + std::ssize(lengths) / 2;
        std::ranges::nth_element(lengths, median);
        apart_ = 0.6 * *median;
    }
}

void Cloth::findAlone() {
    alone_.assign(at_.size(), 0);
    for (const Thread& thread : threads_)
        if (thread.holds) alone_[thread.a] = alone_[thread.b] = 1;
    for (std::size_t i = 0; i < at_.size(); ++i)
        if (out_[panelOf_[i]]) alone_[i] = 1;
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
    if (joined) {
        seamsClosed_ = false;
        drawnInAt_ = -1.0;
        open_.clear();
    }
    measureOpenSeams();  // a seam of a panel left out holds nothing: it is not open any more
    findAlone();
}

// Lists the pairs of particles that could come within `apart_` of each other
// during a step, using a grid of cells to look only nearby.
void Cloth::findClosePairs(double fastestNow) {
    close_.clear();
    if (!fabric_.collidesWithItself || apart_ <= 0.0 || at_.empty()) return;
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
    const double neighbours = neighbourly * apart_;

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
                        // apart by the mesh itself: an edge joins them, or nearly.
                        if (panelOf_[i] == panelOf_[j]) {
                            const Vec2 flat = flat_[j] - flat_[i];
                            if (dot(flat, flat) < neighbours * neighbours) continue;
                        }
                        close_.push_back({i, j});
                    }
                }
    }
    // A slot can also hold a cell further away: its particles are out of range and left out.
}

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
        // A value at the spot, from the values at the mesh's points.
        constexpr Vec3 blend(const Vec3* values) const { return values[corners[0]] * weight[0] + values[corners[1]] * weight[1] + values[corners[2]] * weight[2]; }
    };
    Found find(Vec2 spot) const {
        if (cells_.empty()) return {};
        if (spot.x >= box_.min.x && spot.x <= box_.max.x && spot.y >= box_.min.y && spot.y <= box_.max.y)
            for (const uint32_t t : cells_[static_cast<std::size_t>(rowOf(spot.y)) * columns_ + columnOf(spot.x)]) {
                const std::array<double, 3> weight = weights(t, spot);
                if (weight[0] >= -1e-9 && weight[1] >= -1e-9 && weight[2] >= -1e-9) return {mesh_.triangles[t], weight};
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

Cloth Cloth::resumed(const ClothMesh& mesh, const Placement& positions, double time, bool sewn) {
    Cloth cloth(mesh, positions);
    cloth.time_ = time;
    if (sewn) {
        for (Thread& thread : cloth.threads_) thread.left = 0.0;
        cloth.seamsClosed_ = true;
        cloth.listOpenSeams();  // sewn as far as it got: what is open was given up on
    } else if (cloth.drawnInAt_ >= 0.0) {
        cloth.drawnInAt_ = time;  // the threads were drawn in just now, not at time zero
    }
    return cloth;
}

Cloth Cloth::continued(const ClothMesh& mesh, const Placement& arrangedNow, const Cloth& before, const ClothMesh& beforeMesh,
                       const std::vector<Moved>& moved) {
    // Where every particle starts, and how fast it is moving.
    Placement start = arrangedNow;
    start.resize(mesh.panels.size());
    std::vector<std::vector<Vec3>> speed(mesh.panels.size());
    std::vector<Waiting> waiting;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const PanelMesh& panel = mesh.panels[p];
        speed[p].assign(panel.points.size(), Vec3{});
        const auto motion = std::ranges::find(moved, panel.panel, &Moved::panel);
        // The same panel's cloth: in the cloth so far, or else what has waited
        // since it last had some.
        const PanelMesh* was = nullptr;
        const Vec3* wasAt = nullptr;
        const Vec3* wasSpeed = nullptr;  // none: it has waited, at rest
        const auto earlier = std::ranges::find(beforeMesh.panels, panel.panel, &PanelMesh::panel);
        const auto old = static_cast<std::size_t>(earlier - beforeMesh.panels.begin());
        if (old < beforeMesh.panels.size() && old < before.firstOf_.size() && before.firstOf_[old] != none) {
            was = &*earlier;
            wasAt = before.at_.data() + before.firstOf_[old];
            wasSpeed = before.speed_.data() + before.firstOf_[old];
        } else {
            const auto kept = std::ranges::find(before.waiting_, panel.panel, [](const Waiting& w) { return w.mesh.panel; });
            if (kept == before.waiting_.end()) continue;
            was = &kept->mesh;
            wasAt = kept->at.data();
        }
        if (panel.triangles.empty()) {  // no cloth for now: what it had waits
            Waiting& kept = waiting.emplace_back(*was, std::vector<Vec3>(wasAt, wasAt + was->points.size()));
            if (motion != moved.end())
                for (Vec3& at : kept.at) at = motion->motion(at);
            continue;
        }
        if (start[p].size() != panel.points.size()) continue;
        const Locator locator(*was);
        // Spots are matched relative to the anchor, which moves with the
        // panel's sewn edges: a longer skirt keeps its waist and grows at the hem.
        const Vec2 shift = was->anchor - panel.anchor;
        // A new wrap bends the panel itself, which no motion through space does:
        // each particle goes where the new arrangement puts its spot, plus how
        // far it hung from where the old arrangement put it.
        std::vector<Vec3> arrangedBefore;
        if (motion != moved.end() && motion->motion.before.wrap != motion->motion.after.wrap) arrangedBefore = arrangedPanel(motion->motion.before, *was);
        for (std::size_t i = 0; i < panel.points.size(); ++i) {
            const Locator::Found found = locator.find(panel.points[i] + shift);
            start[p][i] = found.blend(wasAt);
            if (wasSpeed) speed[p][i] = found.blend(wasSpeed);
            if (motion == moved.end()) continue;
            if (arrangedBefore.empty()) {
                start[p][i] = motion->motion(start[p][i]);
            } else {
                start[p][i] = arrangedNow[p][i] + motion->motion.turned(start[p][i] - found.blend(arrangedBefore.data()));
            }
            speed[p][i] = motion->motion.turned(speed[p][i]);
        }
    }
    Cloth cloth(mesh, start, before.fabric_);
    for (std::size_t p = 0; p < mesh.panels.size(); ++p)
        if (cloth.firstOf_[p] != none) std::ranges::copy(speed[p], cloth.speed_.begin() + cloth.firstOf_[p]);
    cloth.time_ = before.time_;
    cloth.waiting_ = std::move(waiting);
    return cloth;
}

std::optional<uint32_t> Cloth::particleAt(uint32_t panel, uint32_t point) const {
    if (panel >= firstOf_.size() || firstOf_[panel] == none || point >= positions_[panel].size()) return std::nullopt;
    return firstOf_[panel] + point;
}

double Cloth::gapOf(const Thread& thread) const { return length(at_[thread.b] - at_[thread.a]); }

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

void Cloth::step(const Body& body) {
    constexpr double h = stepSeconds / subSteps;
    const double thickness = fabric_.thickness;

    // What each particle could reach during this step: only that is looked at
    // in the sub-steps. How far a particle can get follows from how fast the
    // cloth is moving now, with room for what gravity and the seams can add.
    const double fastestNow = fastest();
    const double reach = thickness + 0.2 + 1.5 * stepSeconds * (fastestNow + gravity * stepSeconds + seamSpeed);
    clearance_.assign(at_.size(), outOfReach);
    stepFrom_ = at_;
    // How much nearer the body can come, at most, for each cm a particle
    // moves: what the grid of its distances allows.
    const DistanceField* const field = body.field.get();
    const double nearing = field ? std::max(1.0, std::numbers::sqrt3 * field->steepest()) : 1.0;
    for (std::size_t i = 0; field && i < at_.size(); ++i) {
        if (lightness_[i] == 0.0) continue;
        if (const double away = field->contact(at_[i]).distance; away < reach) clearance_[i] = away;
    }
    share(edges_, fabric_.stretch, h * h);
    share(folds_, fabric_.bend, h * h);
    findClosePairs(fastestNow);
    // While stitches are still being drawn closed the cloth is as good as
    // held in place: it barely feels its weight, so the pieces meet where
    // they were arranged instead of falling to the floor first.
    const double weight = gravity * (sewing() ? heldWhileSewing : 1.0);
    // Nor does the body's friction hold it back then: a seam pulling cloth
    // along the body would be held open by it.
    const double friction = sewing() ? 0.0 : fabric_.friction;
    for (int sub = 0; sub < subSteps; ++sub) {
        // Move freely.
        for (std::size_t i = 0; i < at_.size(); ++i) {
            before_[i] = at_[i];
            if (lightness_[i] == 0.0) continue;
            speed_[i].y -= weight * h;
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
            if (pass == 0) solve(folds_);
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
                if (!bodyInReach && at_[i].y >= thickness) continue;  // nothing within reach
                const auto pushOut = [&](Vec3 outward, double depth) {
                    at_[i] = at_[i] + outward * depth;
                    const Vec3 moved = at_[i] - before_[i];
                    const Vec3 sideways = moved - outward * dot(moved, outward);
                    const double slid = length(sideways);
                    if (slid > 1e-12) at_[i] = at_[i] - sideways * (std::min(slid, friction * depth) / slid);
                };
                if (bodyInReach) {
                    // Still clear of the body: since the step began it has not
                    // moved far enough to touch it, so nothing asked here could
                    // push it out. Most of a garment is clear most of the time.
                    const Vec3 moved = at_[i] - stepFrom_[i];
                    const double room = clearance_[i] - thickness;
                    const bool clear = room > 0.0 && nearing * nearing * dot(moved, moved) < room * room;
                    if (!clear) {
                        const Contact contact = field->contact(at_[i]);
                        if (contact.distance < thickness) pushOut(contact.outward, thickness - contact.distance);
                    }
                }
                if (at_[i].y < thickness) pushOut({0.0, 1.0, 0.0}, thickness - at_[i].y);
            }
        }
        // The speed is whatever movement is left.
        const double keep = std::max(0.0, 1.0 - fabric_.airDrag * h);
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
    time_ += stepSeconds;
    measureOpenSeams();
    checkTheSeams();
    for (std::size_t p = 0; p < firstOf_.size(); ++p)
        if (firstOf_[p] != none) std::ranges::copy_n(at_.begin() + firstOf_[p], std::ssize(positions_[p]), positions_[p].begin());
}

double Cloth::fastest() const {
    double squared = 0.0;
    for (const Vec3& v : speed_) squared = std::max(squared, dot(v, v));
    return std::sqrt(squared);
}

void Cloth::checkTheSeams() {
    if (seamsClosed_) return;
    if (std::ranges::any_of(threads_, [](const Thread& t) { return t.holds && t.left > 0.0; })) return;
    if (drawnInAt_ < 0.0) drawnInAt_ = time_;
    const bool allClosed = std::ranges::all_of(threads_, [&](const Thread& t) { return !t.holds || gapOf(t) <= closedWithin; });
    seamsClosed_ = allClosed || time_ - drawnInAt_ >= givingUpAfter;
    if (seamsClosed_ && !allClosed) listOpenSeams();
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

bool Cloth::sound() const {
    return std::ranges::all_of(at_, somewhere);
}

} // namespace twintailor::sim
