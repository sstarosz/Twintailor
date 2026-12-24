#include "ClothMesher.h"
#include "twintailor/session/Editor.h"
#include "twintailor/sim/Mesh.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <format>
#include <optional>
#include <utility>

namespace twintailor::session {

namespace {

// Whether every panel of the mesh is one the document has.
bool fits(const sim::ClothMesh& mesh, const Document& doc) {
    return std::ranges::all_of(mesh.panels, [&](const sim::PanelMesh& panel) { return doc.contains(panel.panel); });
}

// The mesh without the panels the document no longer has, and their stitches.
sim::ClothMesh withoutTheGone(const sim::ClothMesh& mesh, const Document& doc) {
    sim::ClothMesh kept;
    std::vector<std::optional<std::uint32_t>> now;  // each panel's place among those kept
    for (const sim::PanelMesh& panel : mesh.panels) {
        now.emplace_back();
        if (!doc.contains(panel.panel)) continue;
        now.back() = static_cast<std::uint32_t>(kept.panels.size());
        kept.panels.push_back(panel);
    }
    for (sim::Stitch stitch : mesh.stitches) {
        const std::optional<std::uint32_t> a = now[stitch.panelA], b = now[stitch.panelB];
        if (!a || !b) continue;
        stitch.panelA = *a;
        stitch.panelB = *b;
        kept.stitches.push_back(stitch);
    }
    return kept;
}

std::vector<Placed> placesOf(const Document& doc, const sim::ClothMesh& mesh) {
    std::vector<Placed> places;
    for (const sim::PanelMesh& panelMesh : mesh.panels) {
        if (!doc.contains(panelMesh.panel)) continue;
        // The table places a panel that has no place in space of its own yet.
        Arrangement where = sim::arrangementOf(doc, panelMesh);
        where.anchor.reset();
        where.placed = true;  // standing where the table has it, or given that same place: no move
        places.push_back({panelMesh.panel, where});
    }
    return places;
}

} // namespace

// A mesh is made again only when the outlines were evaluated again or are to be
// meshed otherwise. Where a panel is, on the table or in space, does not change its mesh. In the
// background a mesh takes 8 to 50 ms to make, which a frame cannot wait for
// while a corner is dragged: the last one made is shown until the next is done,
// and the next is always made from the newest outlines.
bool ClothMesher::remesh(const Editor& editor, bool now, const KeptPanels& kept) {
    const bool wait = now || threading_ == Threading::OneStepPerAdvance;
    const Document& doc = editor.document();
    bool changed = takeIfMade(doc, wait);
    // A panel taken away must leave the mesh at once: everything that shows
    // the mesh looks its panels up in the document.
    if (!fits(*mesh_, doc)) {
        if (making_.mesh.valid()) changed |= takeIfMade(doc, true);
        if (!fits(*mesh_, doc)) {
            try {
                make(editor, kept);
            } catch (const std::exception& problem) {
                couldNotMake(stateOf(editor, kept), problem.what());
                mesh_ = std::make_shared<const sim::ClothMesh>(withoutTheGone(*mesh_, doc));
                ++made_;
            }
            changed = true;
        }
    }
    if (!making_.mesh.valid() && (keepsMoreThan(kept) || behind(editor.meshVersion())) && (wait || !stillDragged(editor))) {
        // The work has its own copies; nothing is shared with it but the outlines, which never change.
        making_.of = stateOf(editor, kept);
        try {
            making_.mesh = std::async(wait ? std::launch::deferred : std::launch::async, [copy = doc, shapes = editor.sharedShapes(), before = kept.before ? kept.before : mesh_, panels = kept.panels] {
                return std::make_shared<const sim::ClothMesh>(sim::meshOf(copy, *shapes, {.before = before.get(), .kept = panels}));
            });
        } catch (const std::exception& problem) {  // no memory for the copy, or no thread
            couldNotMake(making_.of, problem.what());
        }
        changed |= takeIfMade(doc, wait);
    }
    return changed;
}

bool ClothMesher::keepsMoreThan(const KeptPanels& kept) const {
    return std::ranges::any_of(meshed_.kept, [&](PanelId panel) { return !std::ranges::contains(kept.panels, panel); });
}

ClothMesher::Of ClothMesher::stateOf(const Editor& editor, const KeptPanels& kept) { return {.version = editor.meshVersion(), .shapes = editor.shapesVersion(), .kept = kept.panels}; }

// Whether a drag is under way that leaves the outlines as they are and has not stood still for a moment: the
// 3D view has nothing to follow then, and a mesh of each number it passes would be thrown away.
bool ClothMesher::stillDragged(const Editor& editor) {
    constexpr std::chrono::milliseconds aMoment{200};
    const auto now = std::chrono::steady_clock::now();
    if (seen_ != editor.meshVersion()) {
        seen_ = editor.meshVersion();
        seenAt_ = now;
    }
    return editor.unfinished() && meshed_.shapes == editor.shapesVersion() && now - seenAt_ < aMoment;
}

void ClothMesher::make(const Editor& editor, const KeptPanels& kept) {
    const std::shared_ptr<const sim::ClothMesh> before = kept.before ? kept.before : mesh_;
    mesh_ = std::make_shared<const sim::ClothMesh>(sim::meshOf(editor.document(), editor.shapes(), {.before = before.get(), .kept = kept.panels}));
    meshed_ = stateOf(editor, kept);
    failed_.reset();
    ++made_;
}

bool ClothMesher::takeIfMade(const Document& doc, bool wait) {
    if (!making_.mesh.valid()) return false;
    if (!wait && making_.mesh.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
    std::shared_ptr<const sim::ClothMesh> made;
    try {
        made = making_.mesh.get();
    } catch (const std::exception& problem) {
        couldNotMake(making_.of, problem.what());
        return false;
    }
    // Made before a panel was taken away: of no use; the next one is made at once.
    if (!fits(*made, doc)) return false;
    mesh_ = std::move(made);
    meshed_ = making_.of;
    ++made_;
    return true;
}

// Not tried again until the document changes: each try could take as long, and fail the same.
void ClothMesher::couldNotMake(Of state, const char* why) {
    failed_ = state.version;
    meshed_ = std::move(state);
    problem_ = std::format("The cloth mesh could not be made ({}), so the one before is shown. Undo the last change, or save your work and start Twintailor again.", why);
}

bool ClothMesher::arrange(const Document& doc, bool remeshed) {
    std::vector<Placed> places = placesOf(doc, *mesh_);
    if (!remeshed && places == places_) return false;
    arranged_ = sim::arranged(doc, *mesh_);
    places_ = std::move(places);
    return true;
}

void ClothMesher::forget() {
    if (making_.mesh.valid()) making_.mesh.wait();
    making_ = {};
    mesh_ = std::make_shared<const sim::ClothMesh>();
    meshed_ = {};
    arranged_.clear();
    places_.clear();
    failed_.reset();
    problem_.reset();
}

std::optional<std::string> ClothMesher::takeProblem() { return std::exchange(problem_, std::nullopt); }

} // namespace twintailor::session
