#pragma once
// A Scene of a document: its panels meshed, and its avatar made ready to collide with. An ordinary function, on the
// thread that calls it.
//
//   cloth::BuildProgress progress;
//   cloth::BuildResult built = cloth::buildScene(next, previousSource, world.scene(), stop, progress);
//   if (cloth::Scene* scene = std::get_if<cloth::Scene>(&built)) { world.apply(std::move(*scene)); }

#include <atomic>
#include <cstdint>
#include <stop_token>
#include <string>
#include <variant>

#include "twintailor/cloth/Scene.h"
#include "twintailor/sim/Body.h"

namespace twintailor {
struct Result;
}  // namespace twintailor

namespace twintailor::cloth {

// What a scene is built from. None of it changes once it is handed over.
struct SceneSource {
    Shared<Document> document;
    Shared<Result> shapes;          // the document's outlines, evaluated
    std::uint64_t meshVersion = 0;  // another one: the panels are meshed anew (Editor::meshVersion)
};

// Written by the thread that builds, read by any.
struct BuildProgress {
    std::atomic<bool> buildingCollider = false;
    sim::Progress collider;
};

struct BuildProblem {
    std::string message;
};
struct BuildStopped {};
using BuildResult = std::variant<Scene, BuildProblem, BuildStopped>;

// A panel of a rest shape as the document has it: where it is arranged, what it is worn over, whether it moves.
PanelRestShape panelOf(const Document& document,
                       Shared<PanelMesh> mesh);

// What `previous` has and `next` did not change is taken over: the avatar's collider, and every panel's mesh that came
// out the same. Only the collider is given up when `stop` asks: a mesh is always finished.
BuildResult buildScene(const SceneSource& next,
                       const SceneSource& previousSource,
                       const Scene& previous,
                       const std::stop_token& stop,
                       BuildProgress& progress);

}  // namespace twintailor::cloth
