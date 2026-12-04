#include "twintailor/session/Session.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <new>

#include "twintailor/core/Find.h"
#include "SessionState.h"

namespace twintailor::session {

// ---- Another document, and saving ----------------------------------------------------

bool Session::open(Document document, SceneState state) {
    note("Open a pattern");
    try {
        editor_.replace(std::move(document));  // first: until it is done, nothing has changed
    } catch (const std::bad_alloc&) {
        return false;
    }
    dropCloth();
    state_->playedAt.reset();
    state_->mesher.forget();
    state_->drapes.clear();
    state_->body.showInstead(nullptr);
    const std::optional<SavedDrape> drape = std::exchange(state.drape, std::nullopt);
    state_->scene = std::move(state);
    forgetTheGone();
    state_->simulation->leaveOut(state_->scene.frozen);
    followAvatar();
    state_->shownStep = editor_.step();
    // The mesh is of this document before any frame: the views and Play have no other to start from.
    if (drape) {
        hang(*drape);
    } else {
        state_->mesher.remesh(editor_, true);
        state_->mesher.arrange(editor_.document(), true);
    }
    markSaved();
    ++state_->sceneVersion;
    return true;
}

SceneState Session::state() const {
    SceneState state = state_->scene;
    eraseGone(state.frozen, document());  // a panel just removed, not yet forgotten
    eraseGone(state.hidden, document());
    eraseGone(state.hiddenSeams, document());
    if (!clothShown()) return state;
    const Simulation::News& cloth = state_->cloth;
    SavedDrape drape{.time = cloth.time, .sewing = cloth.sewing, .panels = {}};
    const std::vector<sim::PanelMesh>& panels = cloth.mesh->panels;
    for (std::size_t p = 0; p < panels.size() && p < cloth.positions.size(); ++p) {
        const sim::PanelMesh& panel = panels[p];
        const std::vector<Vec3>& at = cloth.positions[p];
        if (panel.triangles.empty() || at.size() != panel.points.size() || !document().contains(panel.panel)) continue;
        // Which cloth is draped matters only while seams are closing.
        const bool draped = cloth.sewing && std::ranges::contains(cloth.draped, static_cast<std::uint32_t>(p));
        drape.panels.push_back({.panel = panel.panel, .anchor = panel.anchor, .flat = panel.points, .at = at, .triangles = panel.triangles, .draped = draped});
    }
    if (!drape.panels.empty()) state.drape = std::move(drape);
    return state;
}

// Hangs a drape from a file on the document's mesh, paused. Where a panel is
// meshed as it was when it was saved, every particle is exactly where it was;
// where it is not (a later version may mesh otherwise), the cloth is carried
// over as it is after a change of the pattern.
void Session::hang(const SavedDrape& drape) {
    ClothMesher& mesher = state_->mesher;
    mesher.make(editor_);
    mesher.arrange(document(), true);
    const std::shared_ptr<const sim::ClothMesh>& mesh = mesher.mesh();

    sim::ClothMesh then;
    sim::Placement thenAt;
    for (const DrapedPanel& draped : drape.panels) {
        if (draped.triangles.empty() || draped.at.size() != draped.flat.size()) continue;
        sim::PanelMesh panel;
        panel.panel = draped.panel;
        panel.points = draped.flat;
        panel.triangles = draped.triangles;
        panel.anchor = draped.anchor;
        then.panels.push_back(std::move(panel));
        thenAt.push_back(draped.at);
    }
    if (then.panels.empty()) return;

    sim::Placement positions = mesher.arranged();
    positions.resize(mesh->panels.size());
    std::vector<std::size_t> otherwise;  // panels meshed differently now
    std::vector<std::uint32_t> draped;   // panels whose cloth keeps its weight while seams close
    for (std::size_t p = 0; p < mesh->panels.size(); ++p) {
        const sim::PanelMesh& now = mesh->panels[p];
        const auto was = std::ranges::find(then.panels, now.panel, &sim::PanelMesh::panel);
        if (was == then.panels.end()) continue;
        const auto saved = std::ranges::find(drape.panels, now.panel, &DrapedPanel::panel);
        if (saved != drape.panels.end() && (saved->draped || !drape.sewing)) draped.push_back(static_cast<std::uint32_t>(p));
        const bool same = was->triangles == now.triangles && std::ranges::equal(was->points, now.points, [](const Vec2& a, const Vec2& b) {
                              return std::abs(a.x - b.x) < 1e-9 && std::abs(a.y - b.y) < 1e-9;
                          });
        if (same) positions[p] = thenAt[static_cast<std::size_t>(was - then.panels.begin())];
        else otherwise.push_back(p);
    }
    if (!otherwise.empty()) {
        const sim::Cloth old = sim::Cloth::resumed(then, thenAt, drape.time, true);
        const sim::Cloth carried = sim::Cloth::continued(*mesh, mesher.arranged(), old, then);
        for (std::size_t p : otherwise) positions[p] = carried.positions()[p];
    }

    state_->simulation->resume(mesh, positions, drape.time, drape.sewing, state_->bodyForCloth(), draped);
    state_->bodyInUse = state_->bodyNow();
    state_->clothPlaced = mesher.places();
    holdAsTold(mesh, std::move(positions), drape.time, drape.sewing, std::move(draped));
}

bool Session::clothAsSaved() const {
    const State::Saved& saved = state_->saved;
    const Simulation::News& cloth = state_->cloth;
    if (!clothShown() || !saved.cloth) return clothShown() == saved.cloth;
    if (cloth.time != saved.time) return false;
    return std::ranges::equal(cloth.positions, saved.positions, [](const std::vector<Vec3>& now, const std::vector<Vec3>& then) {
        // Far below what can be seen: a drape carried over to the same mesh comes out this near.
        return std::ranges::equal(now, then, [](Vec3 a, Vec3 b) {
            const Vec3 off = a - b;
            return std::abs(off.x) <= 1e-6 && std::abs(off.y) <= 1e-6 && std::abs(off.z) <= 1e-6;
        });
    });
}

bool Session::unsaved() const {
    const auto same = [](const auto& a, const auto& b) { return std::ranges::is_permutation(a, b); };
    const SceneState& now = state_->scene;
    const SceneState& saved = state_->saved.scene;
    return editor_.unsaved() || now.bodyHidden != saved.bodyHidden || now.bodySeeThrough != saved.bodySeeThrough || now.groundOff != saved.groundOff || !same(now.frozen, saved.frozen) ||
           !same(now.hidden, saved.hidden) || !same(now.hiddenSeams, saved.hiddenSeams) || clothShown() != state_->saved.cloth || state_->clothMoved;
}

void Session::markSaved() {
    editor_.markSaved();
    state_->saved = {.scene = state_->scene, .cloth = clothShown(), .time = 0.0, .positions = {}};
    if (state_->saved.cloth) {
        state_->saved.time = state_->cloth.time;
        state_->saved.positions = state_->cloth.positions;
    }
    state_->clothMoved = false;
}

// ---- Export --------------------------------------------------------------------------

bool Session::hasGarment() const {
    const Document& doc = document();
    // The panels meshOf() makes cloth of.
    return std::ranges::any_of(editor_.shapes().panels, [&](const PanelResult& panel) {
        return doc.contains(panel.panel) && !doc.get(panel.panel).construction && !panel.pattern.edges.empty();
    });
}

std::expected<sim::Obj, std::string> Session::obj() {
    note("Export OBJ");
    followBody();
    followShapes(true);
    if (state_->mesher.failed(editor_.shapesVersion())) {
        state_->toTell.reset();  // said here
        return std::unexpected("The cloth mesh could not be made, so there is nothing to export of the pattern as it is. Undo the last change and export again.");
    }
    state_->simulation->waitForChanges();
    if (const std::optional<std::string> problem = takeNews()) return std::unexpected(*problem + " Export again.");
    sim::Obj obj = sim::objOf(document(), shownMesh(), shownPositions(), {.leftOut = state_->scene.hidden});
    if (obj.panels > 0) return obj;
    if (obj.leftOut > 0) return std::unexpected("There is nothing to export: the panels with cloth are hidden. Show one in the Outliner and export again.");
    return std::unexpected("There is nothing to export. Draw a panel on the table, or put right the one that has no cloth, and export again.");
}

} // namespace twintailor::session
