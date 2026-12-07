// A cloth made from an earlier one: carried over to a pattern that has
// changed, or brought back as it was.

#include "twintailor/sim/Cloth.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

#include "Arranging.h"
#include "ClothShared.h"

namespace twintailor::sim {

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
        // far it hung from where the old arrangement put it. A panel that does
        // not start where its own arrangement says (a skirt hung from its band)
        // is not bent by it.
        std::vector<Vec3> arrangedBefore;
        if (motion != moved.end() && motion->motion.before.wrap != motion->motion.after.wrap && arrangedNow[p] == arrangedPanel(motion->motion.after, panel))
            arrangedBefore = arrangedPanel(motion->motion.before, *was);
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
