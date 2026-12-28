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

Simulator::Simulator() = default;
Simulator::~Simulator() = default;

void Simulator::clear() {
    m_solver.reset();
    m_mesh.reset();
    m_waiting.clear();
    m_unchanged.reset();
}

void Simulator::pin(uint32_t panel,
                    uint32_t point) {
    if (m_solver) {
        m_solver->pin(panel, point);
    }
}

bool Simulator::step(const StepInput& input) {
    if (!m_solver) {
        return false;
    }
    if (!m_unchanged || m_unchanged->input != input) {
        leaveOut(input.deactivated, input.frozen);
        hold(input.hold);
        m_unchanged = Unchanged{.input = input};
    }
    if (m_unchanged->resting) {
        return false;
    }
    m_solver->step(input.environment);
    lookIfResting();
    return true;
}

void Simulator::leaveOut(const std::vector<PanelId>& panels,
                         const std::vector<PanelId>& frozen) {
    const auto inMesh = [&](const std::vector<PanelId>& wanted) {
        std::vector<uint32_t> found;
        for (std::size_t p = 0; p < m_mesh->panels.size(); ++p) {
            if (std::ranges::contains(wanted, m_mesh->panels[p].panel)) {
                found.push_back(static_cast<uint32_t>(p));
            }
        }
        return found;
    };
    m_solver->leaveOut(inMesh(panels), inMesh(frozen));
}

void Simulator::hold(const std::optional<Hold>& hold) {
    const auto panel = hold ? std::ranges::find(m_mesh->panels, hold->panel, &PanelMesh::panel) : m_mesh->panels.end();
    if (panel == m_mesh->panels.end()) {
        m_solver->letGo();
        return;
    }
    m_solver->hold(static_cast<uint32_t>(panel - m_mesh->panels.begin()), hold->point, hold->to);
}

// Where the cloth is in between does not count: a hem that twitches and comes back is still.
void Simulator::lookIfResting() {
    constexpr int steps = 60;
    Unchanged& since = *m_unchanged;
    if (m_solver->sewing() || m_solver->holding()) {
        since.secondAgo.reset();
        return;
    }
    if (since.secondAgo && ++since.stepsOfSecond < steps) {
        return;
    }
    const auto near = [](Vec3 a, Vec3 b) { return length(a - b) <= stillWithin; };
    since.resting = since.secondAgo && std::ranges::equal(positions(), *since.secondAgo,
                                                          [&](const auto& a, const auto& b) { return std::ranges::equal(a, b, near); });
    since.secondAgo = positions();
    since.stepsOfSecond = 0;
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
const StepTimes& Simulator::lastStep() const {
    static const StepTimes none;
    return m_solver ? m_solver->lastStep() : none;
}
std::vector<std::vector<float>> Simulator::watched(Watched what) const {
    return m_solver ? m_solver->watched(what) : std::vector<std::vector<float>>{};
}

namespace {

void remember(xpbd::Solver& solver,
              const SolverMemory& memory) {
    solver.goOnTrying(memory.eagerness, memory.pushedOut);
    solver.parts().remember(memory.eagernessOfParts, memory.leastOfParts, memory.lookedForParts);
    solver.searchFirst(memory.searchedAt, memory.searchedWithin);
    solver.goOnAsItWent(memory.stopped, memory.goesWith);
    solver.findSkinFirst(memory.skinFoundAt);
}

void copyMemory(const xpbd::Solver& solver,
                SolverMemory& into) {
    solver.triedSoFar(into.eagerness, into.pushedOut);
    solver.parts().remembered(into.eagernessOfParts, into.leastOfParts, into.lookedForParts);
    solver.searched(into.searchedAt, into.searchedWithin);
    solver.wentOn(into.stopped, into.goesWith);
    solver.skinFound(into.skinFoundAt);
}

}  // namespace

void Simulator::setSnapshot(const ClothSnapshot& snapshot) {
    if (!snapshot.mesh) {
        clear();
        return;
    }
    const ClothMesh& mesh = *snapshot.mesh;
    const Drape start{.at = snapshot.positions,
                      .speed = snapshot.speeds,
                      .put = std::vector<Put>(mesh.panels.size(), Put::Carried),
                      .draped = snapshot.draped,
                      .time = snapshot.time};
    auto solver = std::make_unique<xpbd::Solver>(mesh, start);
    remember(*solver, snapshot.memory);
    if (!snapshot.sewing) {
        solver->countAsSewn();
        for (uint32_t p = 0; p < mesh.panels.size(); ++p) {
            if (!std::ranges::contains(snapshot.draped, p)) {
                solver->neverHung(p);
            }
        }
    }
    m_solver = std::move(solver);
    m_mesh = snapshot.mesh;
    m_waiting.clear();
    m_unchanged.reset();
    leaveOut(snapshot.deactivated, snapshot.frozen);
}

void Simulator::copySnapshot(ClothSnapshot& into) const {
    if (!m_solver) {
        into = {};
        return;
    }
    into.mesh = m_mesh;
    into.positions = m_solver->positions();
    into.speeds.resize(into.positions.size());
    for (std::size_t p = 0; p < into.speeds.size(); ++p) {
        into.speeds[p].assign_range(m_solver->speeds(p));
    }
    into.time = m_solver->time();
    into.sewing = m_solver->sewing();
    into.draped = m_solver->draped();
    into.deactivated.clear();
    into.frozen.clear();
    for (std::size_t p = 0; p < m_mesh->panels.size(); ++p) {
        if (m_solver->isLeftOut(p)) {
            into.deactivated.push_back(m_mesh->panels[p].panel);
        } else if (m_solver->isFrozen(p)) {
            into.frozen.push_back(m_mesh->panels[p].panel);
        }
    }
    copyMemory(*m_solver, into.memory);
}

void Simulator::setModel(std::shared_ptr<const ClothMesh> mesh,
                         const Placement& arranged,
                         const std::vector<Moved>& moved) {
    // The same mesh, its panels only carried through space and none bent by a new wrap: what holds the cloth
    // together is as it was, so only the carried panels' particles move, as a whole, drape and all. Making it
    // all again would take as long as starting the cloth, on every step of a drag.
    const bool onlyCarried = mesh == m_mesh && positions().size() == mesh->panels.size() &&
                             std::ranges::none_of(moved, [](const Moved& m) { return m.motion.before.wrap != m.motion.after.wrap; });
    if (time() == 0.0) {
        m_solver = std::make_unique<xpbd::Solver>(*mesh, Drape{.at = arranged});
    } else if (onlyCarried) {
        carry(moved);
    } else {
        carryOver(*mesh, arranged, moved);
    }
    m_mesh = std::move(mesh);
    m_unchanged.reset();
}

void Simulator::carry(const std::vector<Moved>& moved) {
    const double closed = m_solver->closedAfterAChange();
    m_solver->letGo();  // a hand holds it again where the simulation says
    for (const Moved& m : moved) {
        const auto found = std::ranges::find(m_mesh->panels, m.panel, &PanelMesh::panel);
        if (found == m_mesh->panels.end()) {
            continue;
        }
        for (Waiting& kept : m_waiting) {
            if (kept.mesh.panel == m.panel) {
                for (Vec3& at : kept.at) {
                    at = m.motion(at);
                }
            }
        }
        m_solver->carry(static_cast<std::size_t>(found - m_mesh->panels.begin()), m.motion);
    }
    m_solver->drawSeamsInAgain(closed);
}

void Simulator::carryOver(const ClothMesh& mesh,
                          const Placement& arrangedNow,
                          const std::vector<Moved>& moved) {
    const ClothMesh& beforeMesh = *m_mesh;
    // Where every particle starts, and how fast it is moving.
    Drape start{.at = arrangedNow, .time = time()};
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
        return panel < beforeMesh.panels.size() && panel < positions().size() && !positions()[panel].empty();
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
            wasAt = positions()[old].data();
            wasSpeed = m_solver->speeds(old).data();
            wasDraped = m_solver->isDraped(old);
            wasJustNow = true;
            start.put[p] = motion == moved.end() ? m_solver->put(old) : Put::Carried;
        } else {
            const auto kept = std::ranges::find(m_waiting, panel.panel, [](const Waiting& w) { return w.mesh.panel; });
            if (kept != m_waiting.end()) {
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
                pieces.push_back({&other, positions()[q].data(), m_solver->speeds(q).data(), m_solver->isDraped(q)});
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
    auto solver = std::make_unique<xpbd::Solver>(mesh, start);
    // Told first who takes no part: a panel that never hung is not draped by the others' seams being shut.
    std::vector<uint32_t> out;
    std::vector<uint32_t> frozen;
    for (std::size_t p = 0; p < mesh.panels.size(); ++p) {
        const auto old = static_cast<std::size_t>(std::ranges::find(beforeMesh.panels, mesh.panels[p].panel, &PanelMesh::panel) -
                                                  beforeMesh.panels.begin());
        if (old >= positions().size()) {
            continue;
        }
        if (m_solver->isLeftOut(old)) {
            out.push_back(static_cast<uint32_t>(p));
        } else if (m_solver->isFrozen(old)) {
            frozen.push_back(static_cast<uint32_t>(p));
        } else {
            continue;
        }
        if (!std::ranges::contains(start.draped, static_cast<uint32_t>(p))) {
            solver->neverHung(static_cast<uint32_t>(p));
        }
    }
    solver->leaveOut(out, frozen);
    solver->keepClosedSeams(m_solver->closedAfterAChange());
    // Made anew the same, as after undo: what could not be pushed out before is not tried at full strength again, and
    // what is near what is as it was found.
    if (mesh == beforeMesh) {
        SolverMemory memory;
        copyMemory(*m_solver, memory);
        remember(*solver, memory);
    }
    m_solver = std::move(solver);
    m_waiting = std::move(waiting);
}

}  // namespace twintailor::sim
