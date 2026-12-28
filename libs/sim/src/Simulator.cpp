#include "twintailor/sim/Simulator.h"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <numeric>
#include <optional>
#include <utility>

#include "Arranging.h"
#include "Drape.h"
#include "Locator.h"
#include "SpotsBefore.h"
#include "twintailor/sim/Normals.h"
#include "xpbd/Solver.h"

namespace twintailor::sim {

Simulator::Simulator(const ClothMesh& mesh,
                     const Placement& start,
                     const std::atomic<bool>* stop)
    : Simulator(std::make_unique<xpbd::Solver>(mesh, Drape{.at = start}, stop)) {}

Simulator::Simulator(std::unique_ptr<xpbd::Solver> solver) : m_solver(std::move(solver)) {}

Simulator::Simulator() = default;
Simulator::Simulator(const Simulator& other)
    : m_solver(other.m_solver ? std::make_unique<xpbd::Solver>(*other.m_solver) : nullptr), m_waiting(other.m_waiting) {}
Simulator& Simulator::operator=(const Simulator& other) {
    if (this != &other) {
        *this = Simulator(other);
    }
    return *this;
}
Simulator::Simulator(Simulator&&) noexcept = default;
Simulator& Simulator::operator=(Simulator&&) noexcept = default;
Simulator::~Simulator() = default;

void Simulator::clear() {
    m_solver.reset();
    m_waiting.clear();
}

void Simulator::pin(uint32_t panel,
                    uint32_t point) {
    if (m_solver) {
        m_solver->pin(panel, point);
    }
}
void Simulator::hold(uint32_t panel,
                     uint32_t point,
                     Vec3 to) {
    if (m_solver) {
        m_solver->hold(panel, point, to);
    }
}
void Simulator::letGo() {
    if (m_solver) {
        m_solver->letGo();
    }
}
bool Simulator::holding() const { return m_solver && m_solver->holding(); }
void Simulator::leaveOut(const std::vector<uint32_t>& panels,
                         const std::vector<uint32_t>& frozen,
                         const std::atomic<bool>* stop) {
    if (m_solver) {
        m_solver->leaveOut(panels, frozen, stop);
    }
}
void Simulator::step(const Environment& environment,
                     const std::atomic<bool>* stop) {
    if (m_solver) {
        m_solver->step(environment, stop);
    }
}

const Placement& Simulator::positions() const {
    static const Placement none;
    return m_solver ? m_solver->positions() : none;
}
double Simulator::time() const { return m_solver ? m_solver->time() : 0.0; }
double Simulator::fastest() const { return m_solver ? m_solver->fastest() : 0.0; }
bool Simulator::sewing() const { return m_solver && m_solver->sewing(); }
std::vector<uint32_t> Simulator::draped() const { return m_solver ? m_solver->draped() : std::vector<uint32_t>{}; }
bool Simulator::isDraped(uint32_t panel) const { return m_solver && m_solver->isDraped(panel); }
const std::vector<OpenSeam>& Simulator::openSeams() const {
    static const std::vector<OpenSeam> none;
    return m_solver ? m_solver->openSeams() : none;
}
bool Simulator::sound() const { return !m_solver || m_solver->sound(); }
int Simulator::substeps() const { return m_solver ? m_solver->substeps() : 0; }
void Simulator::going(Going& into) const {
    if (!m_solver) {
        into = {};
        return;
    }
    into.speeds.resize(positions().size());
    for (std::size_t p = 0; p < into.speeds.size(); ++p) {
        into.speeds[p].assign_range(m_solver->speeds(p));
    }
    m_solver->triedSoFar(into.eagerness, into.pushedOut);
    m_solver->parts().remembered(into.eagernessOfParts, into.leastOfParts, into.lookedForParts);
    m_solver->searched(into.searchedAt, into.searchedWithin);
    m_solver->wentOn(into.stopped, into.goesWith);
    m_solver->skinFound(into.skinFoundAt);
}
const StepTimes& Simulator::lastStep() const {
    static const StepTimes none;
    return m_solver ? m_solver->lastStep() : none;
}
std::vector<std::vector<float>> Simulator::watched(Watched what) const {
    return m_solver ? m_solver->watched(what) : std::vector<std::vector<float>>{};
}

Simulator Simulator::resumed(const ClothMesh& mesh,
                             const Placement& positions,
                             double time,
                             bool sewn,
                             const Going& going) {
    std::vector<uint32_t> draped(sewn ? mesh.panels.size() : 0);
    std::ranges::iota(draped, uint32_t{0});
    return resumed(mesh, positions, time, sewn, draped, going);
}

Simulator Simulator::resumed(const ClothMesh& mesh,
                             const Placement& positions,
                             double time,
                             bool sewn,
                             const std::vector<uint32_t>& draped,
                             const Going& going) {
    const Drape start{
        .at = positions, .speed = going.speeds, .put = std::vector<Put>(mesh.panels.size(), Put::Carried), .draped = draped, .time = time};
    Simulator cloth(std::make_unique<xpbd::Solver>(mesh, start));
    cloth.m_solver->goOnTrying(going.eagerness, going.pushedOut);
    cloth.m_solver->parts().remember(going.eagernessOfParts, going.leastOfParts, going.lookedForParts);
    cloth.m_solver->searchFirst(going.searchedAt, going.searchedWithin);
    cloth.m_solver->goOnAsItWent(going.stopped, going.goesWith);
    cloth.m_solver->findSkinFirst(going.skinFoundAt);
    if (!sewn) {
        return cloth;
    }
    cloth.m_solver->countAsSewn();
    for (uint32_t p = 0; p < mesh.panels.size(); ++p) {
        if (!std::ranges::contains(draped, p)) {
            cloth.m_solver->neverHung(p);
        }
    }
    return cloth;
}

Simulator Simulator::carried(const ClothMesh& mesh,
                             const std::vector<Moved>& moved) const {
    Simulator cloth = *this;
    cloth.letGo();  // a hand holds it again where the simulation says
    for (const Moved& m : moved) {
        const auto found = std::ranges::find(mesh.panels, m.panel, &PanelMesh::panel);
        if (found == mesh.panels.end()) {
            continue;
        }
        for (Waiting& kept : cloth.m_waiting) {
            if (kept.mesh.panel == m.panel) {
                for (Vec3& at : kept.at) {
                    at = m.motion(at);
                }
            }
        }
        cloth.m_solver->carry(static_cast<std::size_t>(found - mesh.panels.begin()), m.motion);
    }
    cloth.m_solver->drawSeamsInAgain(m_solver->closedAfterAChange());
    return cloth;
}

Simulator Simulator::continued(const ClothMesh& mesh,
                               const Placement& arrangedNow,
                               const Simulator& before,
                               const ClothMesh& beforeMesh,
                               const std::vector<Moved>& moved) {
    // The same mesh, its panels only carried through space and none bent by a new wrap: what holds the cloth
    // together is as it was, so only the carried panels' particles move, as a whole, drape and all. Making it
    // all again would take as long as starting the cloth, on every step of a drag.
    const bool onlyCarried = &mesh == &beforeMesh && before.positions().size() == mesh.panels.size() &&
                             std::ranges::none_of(moved, [](const Moved& m) { return m.motion.before.wrap != m.motion.after.wrap; });
    if (onlyCarried) {
        return before.carried(mesh, moved);
    }

    // Where every particle starts, and how fast it is moving.
    Drape start{.at = arrangedNow, .time = before.time()};
    start.at.resize(mesh.panels.size());
    start.speed.resize(mesh.panels.size());
    start.put.assign(mesh.panels.size(), Put::Arranged);
    start.goesOnFrom.resize(mesh.panels.size());
    std::vector<Waiting> waiting;
    std::vector<std::vector<bool>> sewn;
    sewn.reserve(mesh.panels.size());
    for (const PanelMesh& panel : mesh.panels) {
        sewn.emplace_back(panel.points.size());
    }
    for (const Stitch& stitch : mesh.stitches) {
        sewn[stitch.panelA][stitch.pointA] = sewn[stitch.panelB][stitch.pointB] = true;
    }
    const auto hasCloth = [&](std::size_t panel) {
        return panel < beforeMesh.panels.size() && panel < before.positions().size() && !before.positions()[panel].empty();
    };
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const PanelMesh& panel = mesh.panels[p];
        start.speed[p].assign(panel.points.size(), Vec3{});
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
        if (hasCloth(old)) {
            was = &*earlier;
            wasAt = before.positions()[old].data();
            wasSpeed = before.m_solver->speeds(old).data();
            wasDraped = before.m_solver->isDraped(old);
            wasJustNow = true;
            start.put[p] = motion == moved.end() ? before.m_solver->put(old) : Put::Carried;
        } else {
            const auto kept = std::ranges::find(before.m_waiting, panel.panel, [](const Waiting& w) { return w.mesh.panel; });
            if (kept != before.m_waiting.end()) {
                was = &kept->mesh;
                wasAt = kept->at.data();
                wasDraped = kept->draped;
                start.put[p] = Put::Carried;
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
        if (motion == moved.end()) {
            for (std::size_t q = 0; q < beforeMesh.panels.size(); ++q) {
                const PanelMesh& other = beforeMesh.panels[q];
                if (other.panel == panel.panel || other.whole != panel.whole || !hasCloth(q)) {
                    continue;
                }
                pieces.push_back({&other, before.positions()[q].data(), before.m_solver->speeds(q).data(), before.m_solver->isDraped(q)});
            }
        }
        if (!was && pieces.empty()) {
            continue;  // new cloth, where it is arranged
        }
        if (!was) {
            start.put[p] = Put::Carried;
            wasDraped = std::ranges::any_of(pieces, &Piece::draped);
        }
        if (panel.triangles.empty()) {  // no cloth for now: what it had waits
            if (!was) {
                continue;
            }
            Waiting& kept = waiting.emplace_back(*was, std::vector<Vec3>(wasAt, wasAt + was->points.size()), wasDraped);
            if (motion != moved.end()) {
                for (Vec3& at : kept.at) {
                    at = motion->motion(at);
                }
            }
            continue;
        }
        if (start.at[p].size() != panel.points.size()) {
            continue;
        }
        if (wasDraped) {
            start.draped.push_back(static_cast<uint32_t>(p));
        }
        std::optional<Locator> locator;
        if (was) {
            locator.emplace(*was);
        }
        std::vector<Spot> spots;
        if (was) {
            spots = spotsBefore(panel, sewn[p], *was);
        } else {
            for (const Vec2 point : panel.points) {
                spots.push_back({point});
            }
        }
        // A new wrap bends the panel itself, which no motion through space does:
        // each particle goes where the new arrangement puts its spot, plus how
        // far it hung from where the old arrangement put it.
        std::vector<Vec3> arrangedBefore;
        if (motion != moved.end() && motion->motion.before.wrap != motion->motion.after.wrap) {
            arrangedBefore = arrangedPanel(motion->motion.before, *was);
        }
        std::vector<Vec3> front;
        for (std::size_t i = 0; i < panel.points.size(); ++i) {
            const Vec2 spot = spots[i].at;
            Locator::Found found;
            const Vec3* fromAt = wasAt;
            const Vec3* fromSpeed = wasSpeed;
            const Locator* in = locator ? &*locator : nullptr;
            if (locator) {
                found = locator->find(spot);
            }
            if (!locator || !found.inside || !wasJustNow) {
                // In the piece that has it; with no cloth of its own, beyond the last piece's if none has it.
                for (std::size_t k = 0; k < pieces.size(); ++k) {
                    Piece& piece = pieces[k];
                    if (!piece.locator) {
                        piece.locator.emplace(*piece.mesh);
                    }
                    const Locator::Found of = piece.locator->find(spot);
                    if (!of.inside && (locator || k + 1 < pieces.size())) {
                        continue;
                    }
                    found = of;
                    in = &*piece.locator;
                    fromAt = piece.at;
                    fromSpeed = piece.speed;
                    break;
                }
            }
            const std::optional<Locator::Beyond> beyond = found.inside ? std::nullopt : std::optional(in->beyond(found, spot));
            const auto there = [&](const Vec3* values) { return beyond ? beyond->blend(values) : found.blend(values); };
            start.at[p][i] = there(fromAt);
            if (spots[i].above != 0.0 && locator && in == &*locator) {
                if (front.empty()) {
                    front =
                        clothNormals(ClothMesh{.panels = {*was}, .stitches = {}}, {std::vector<Vec3>(wasAt, wasAt + was->points.size())})
                            .front();
                }
                start.at[p][i] = start.at[p][i] + normalized(found.blend(front.data())) * spots[i].above;
            }
            if (fromSpeed) {
                start.speed[p][i] = there(fromSpeed);
            }
            if (motion == moved.end()) {
                if (beyond && wasDraped) {
                    start.goesOnFrom[p].resize(panel.points.size());
                    start.goesOnFrom[p][i] = beyond->outline.blend(fromAt);
                }
                continue;
            }
            if (arrangedBefore.empty()) {
                start.at[p][i] = motion->motion(start.at[p][i]);
            } else {
                start.at[p][i] = arrangedNow[p][i] + motion->motion.turned(start.at[p][i] - there(arrangedBefore.data()));
            }
            start.speed[p][i] = motion->motion.turned(start.speed[p][i]);
        }
    }
    Simulator cloth(std::make_unique<xpbd::Solver>(mesh, start));
    cloth.m_waiting = std::move(waiting);
    // Told first who takes no part: a panel that never hung is not draped by the others' seams being shut.
    std::vector<uint32_t> out;
    std::vector<uint32_t> frozen;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const auto old = static_cast<std::size_t>(std::ranges::find(beforeMesh.panels, mesh.panels[p].panel, &PanelMesh::panel) -
                                                  beforeMesh.panels.begin());
        if (old >= before.positions().size()) {
            continue;
        }
        if (before.m_solver->isLeftOut(old)) {
            out.push_back(static_cast<uint32_t>(p));
        } else if (before.m_solver->isFrozen(old)) {
            frozen.push_back(static_cast<uint32_t>(p));
        } else {
            continue;
        }
        if (!std::ranges::contains(start.draped, static_cast<uint32_t>(p))) {
            cloth.m_solver->neverHung(static_cast<uint32_t>(p));
        }
    }
    cloth.m_solver->leaveOut(out, frozen);
    cloth.m_solver->keepClosedSeams(before.m_solver->closedAfterAChange());
    // Made anew the same, as after undo: what could not be pushed out before is not tried at full strength again, and
    // what is near what is as it was found.
    if (mesh == beforeMesh) {
        Going going;
        before.going(going);
        cloth.m_solver->goOnTrying(going.eagerness, going.pushedOut);
        cloth.m_solver->parts().remember(going.eagernessOfParts, going.leastOfParts, going.lookedForParts);
        cloth.m_solver->searchFirst(going.searchedAt, going.searchedWithin);
        cloth.m_solver->goOnAsItWent(going.stopped, going.goesWith);
        cloth.m_solver->findSkinFirst(going.skinFoundAt);
    }
    return cloth;
}

}  // namespace twintailor::sim
